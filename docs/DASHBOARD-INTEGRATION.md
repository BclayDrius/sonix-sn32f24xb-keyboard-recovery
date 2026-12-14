# Vendor lighting protocol for host apps (dashboards, tray tools, scripts)

How to control the backlight of a SONiX OEM keyboard (`0c45:8006`, VSG Alnilam VG-KM983 and relatives) from your own software, **using only the commands the
vendor tool itself uses for lighting**. Everything else in the OEM protocol is a flash write; see the warning at the end and the [POSTMORTEM](POSTMORTEM.md).

Sources: static analysis of the vendor driver ([vendor-driver-protocol.md](vendor-driver-protocol.md)), a sibling OEM driver whose lighting packet was
confirmed on hardware ([protocol-ajazz-oem.md](protocol-ajazz-oem.md)), and a host app that drives this keyboard. Items not backed by one of those are marked **unverified**.

## 1. Transport

- One command = one 64-byte payload sent as a **HID feature report, report ID 0** to the keyboard interface (the one whose max feature report size is 64).
  Raw USB equivalent: `SET_REPORT` (`bmRequestType 0x21`, `bRequest 0x09`, `wValue 0x0300`, `wIndex` = interface number, 64 bytes).
- Reading a reply: `GET_REPORT` (`bmRequestType 0xA1`, `bRequest 0x01`, `wValue 0x0300`, 64 bytes).
- Wait about **35 ms** between sending a command and reading its ACK (the vendor value). ACKs are flaky: retry a few times with a short pause before declaring failure.
- On Linux this maps to `hidraw` with `HIDIOCSFEATURE` / `HIDIOCGFEATURE` (65 bytes including the report ID); on macOS to IOKit `IOHIDDeviceSetReport` or direct USB control requests.
- Do **not** hold a second handle open at the same time as the vendor tool.

## 2. ACK conventions

| Firmware | ACK in the 64-byte reply |
|---|---|
| Stock vendor firmware (GamingForce driver) | `reply[3] == 0x01` |
| Sibling AJAZZ driver capture | response byte `[4] == 0x01` of the 65-byte buffer (same position when the report ID is counted) |
| QMK-compatible custom build (`qmk/alnilam`) | `reply[4] == 0x51` (**unverified** in this repo's files; reported by the maintainers of the build) |

A robust host accepts the convention that matches the firmware it detected, and treats "no ACK after retries" as a soft failure that does not stop other work.

## 3. Lighting write sequence

The same five steps as the vendor tool:

| Step | Bytes (64-byte payload, zero padded) | ACK? |
|---|---|---|
| 1. Begin session | `04 18` | yes |
| 2. Select the lighting section | `04 13 00 00 00 00 00 00 00 01` (`payload[8] = 0x01`) | yes |
| 3. Light record | 16 bytes, see below (no `04` prefix) | no |
| 4. Save | `04 02` | yes |
| 5. Apply / leave | `04 F0` | no |

`04 18` followed by `04 F0` is also a safe **handshake**: a firmware that ACKs `04 18` speaks this protocol. After step 5 wait roughly 20 ms before the next write.

## 4. Light record (16 bytes, step 3)

Layout as written by a host app that works on this keyboard:

| Byte | Meaning | Notes |
|---|---|---|
| 0 | mode | effect id; do not send `0` |
| 1 | R | 0..255 |
| 2 | G | 0..255 |
| 3 | B | 0..255 |
| 4..7 | 0 | |
| 8 | rainbow / full-colour flag | 0 = use R,G,B; non-zero = built-in rainbow |
| 9 | brightness | 1..5 in the host app (the vendor tool uses a 1..16 table) |
| 10 | speed | 0..5 |
| 11 | direction | `0` normal, `2` inverted (other values are unstable in the sibling driver) |
| 12..13 | fine brightness (extension) | see section 6; `0` in stock records |
| 14 | `0xAA` | trailer |
| 15 | `0x55` | trailer |

Notes from the sources:

- The vendor driver writes `mode - 8` at byte 0 (its database modes 9..40 become 1..32) and a colour from its colour mapping; a default record is
  `[mode-8, 00 00 FF, 0 0 0 0, IsFull, 0x10, 0x0C, 00, 00 00, AA 55]` ([vendor-driver-protocol.md](vendor-driver-protocol.md), section 6.3).
- The vendor tool never sends brightness 0; the lowest level is 1. In practice the stock firmware **rejects brightness 0 and mode 0**, so "lights off" is implemented
  as a fixed black colour at level 1, not as brightness 0.
- Every lighting write is stored in the keyboard's flash. Coalesce slider drags (for example at most one write per 0.3 s) and do not write on a timer.
- Keep a record of the last brightness so "turn on" restores it.

## 5. Related commands you may see (read, do not send)

| Command | Meaning | Status |
|---|---|---|
| `04 18` / `04 19` | session begin / end | verified in the vendor driver |
| `04 13` | bulk-write type 1: lighting (+ per-key colours) | verified |
| `04 02` | save / checksum, ACK | verified |
| `04 F0` | apply / exit, no reply read | verified bytes, name inferred |
| `04 F1` | "initial command", no reply read | verified bytes, name inferred |
| `04 E0`, `04 AB`, `04 05` | handshake, host-checks-device challenge, device info | verified in driver; not needed for lighting |
| `04 11`, `04 15`, `04 17` | key table, macros, system settings bulk writes | **flash writes: never send casually** |

`04 13` in the bulk-write framing also exists with a 1152-byte payload (18 packets) for per-key colours; the simple 16-byte record above is the single-record path.

## 6. Extension in the custom (QMK-compatible) firmware

The SonixQMK-based build in `qmk/alnilam/` answers this same sequence so that a host app written for the stock firmware keeps working, with two differences:

1. The ACK is `reply[4] == 0x51` (section 2).
2. Bytes 12 and 13 of the light record carry a finer brightness than the 5 stock levels. Stock firmware ignores them (they are `0` in vendor records).
   The exact encoding is defined by that firmware's source and is **not documented here**; treat both differences as unverified until you read the firmware you flash.

A host should therefore: detect which ACK it gets, send bytes 12..13 as `0` unless it knows it talks to the custom build, and never rely on them.

## 7. Minimal reference sequence (pseudocode)

```text
open the 64-byte feature-report interface of 0c45:8006
send(04 18)                 -> expect ACK (retry up to 3 times, 35 ms wait, 50 ms pause)
send(04 13 00*7 01)         -> expect ACK
send(record16)              -> no ACK
send(04 02)                 -> expect ACK  (success if ACKed)
send(04 F0)                 -> no ACK
sleep 20 ms
```

If step 1 or 2 is not acknowledged, close and reopen the device once and retry the whole sequence; if it still fails, report it and stop.

## 8. Warning

Any `04 xx` command that is not in section 3 can be a **configuration write that erases flash first**: in the vendor writer a bulk header makes the firmware spend about
`ceil(len/512) * 35 ms` on an implicit erase before data arrives ([vendor-driver-protocol.md](vendor-driver-protocol.md), section 4). A partial write is a plausible way to kill the firmware.
Do not probe this protocol on a working keyboard. Dump the flash over SWD first ([GUIDE.md](GUIDE.md), section 12).
