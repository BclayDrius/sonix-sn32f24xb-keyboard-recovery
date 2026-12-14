# Guide: recovering a bricked SONiX SN32F24xB keyboard

For anyone whose keyboard (USB `0c45:8006`, MCU SONiX SN32F24XB) stopped responding and who has **no firmware backup**. Written from the VSG Alnilam
VG-KM983 case ([POSTMORTEM](POSTMORTEM.md)), but the method applies to the whole SN32F24xB family. Quick version: [README](../README.md).

Contents: 1 Safety and mindset · 2 Identify · 3 Enter the ISP · 4 Tools · 5 Read-only info · 6 The checksum oracle · 7 Flash page by page ·
8 Sibling firmwares · 9 Matrix pins with discovery maps · 10 Patching · 11 Re-entering the ISP · 12 Prevention · 13 Glossary · 14 FAQ · 15 Legal.

## 1. Safety and mindset

- The ROM bootloader (`0c45:7040`) is in mask ROM. A bad user firmware cannot brick it, so almost every mistake is recoverable by another `BOOT` short.
- The one unrecoverable mistake is the **security-level change**: ISP CMD 3 (lower CS1 to CS0) mass-erases the chip. CMD 4 (enable erase) may do the same.
  Do not send either. Tools in this repo never do.
- A wrong firmware may type ghost keys into your computer. **Lock the screen** or unplug other input when testing an unproven image.
- Work one step at a time and keep a log. Write down checksums before and after every write.
- If an AI agent helps you, load the rules in [AI-PROMPTS.md](AI-PROMPTS.md) first.

## 2. Identify the keyboard

1. USB IDs. macOS: `system_profiler SPUSBDataType` or `ioreg -p IOUSB -l`. Linux: `lsusb`. Windows: Device Manager, hardware IDs.
   Normal mode is `0c45:8006` for this case; the ROM bootloader is `0c45:7040`.
2. The PCB print (for example `130-95102-01 REV:01 2020/07/20`) and the chip marking. SN32F248B / SN32F240B / VS11K09A-1 are the same family
   as far as this guide is concerned.
3. A flash size of 64 KB (1024 pages of 64 B) is what `pagescan info` reports for this family.
4. Find the `BOOT` pad. Photograph the PCB, compare with other boards in the [SonixQMK Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database)
   and with [sonix_dumper](https://github.com/SonixQMK/sonix_dumper) pictures. Many boards also list `BOOT`, `SWCLK`, `SWDIO`, `VCC`, `GND` pads next to the chip.

## 3. Entering the ISP by hardware (`BOOT` pad)

1. Unplug USB.
2. Connect the `BOOT` pad to GND with tweezers or a jumper wire (a pin of the chip's ground or any ground pad).
3. Plug in USB while the short is held. After a second, release it.
4. Check that `0c45:7040` appears (`system_profiler SPUSBDataType`, `lsusb`). The keyboard does not type in this state; that is normal.

If it does not appear: you are not on the right pad, the short was released too early or the cable is power-only. Do not keep trying random pads
with the board powered; unplug between tries.

Some firmwares have a software way in: key combinations such as Fn+Esc or holding Esc while plugging in (QMK builds), or the vendor reset described in section 11.

## 4. Tools

### 4.1 SonixFlasherC (`sonixflasher`)

A CLI flasher for SONiX bootloaders: [SonixQMK/SonixFlasherC](https://github.com/SonixQMK/SonixFlasherC) (GPL-3.0). Needs a C toolchain, `pkg-config` and
`libusb` development files (default backend; `hidapi` is optional).

```bash
git clone https://github.com/SonixQMK/SonixFlasherC
cd SonixFlasherC
make                     # default libusb backend; `make BACKEND=hidapi` for the legacy one
./sonixflasher -v 0c45/7040 -i          # chip info + checksum (read-only)
./sonixflasher -v 0c45/7040 -u          # return to user mode
./sonixflasher -v 0c45/8006 -r hfd -i   # from a running firmware: reboot into the ISP, then print info
```

`-v` takes `VID/PID`, `-f` a raw `.bin` file, `-r` a reboot type (`sonix`, `evision` or `hfd`), `-i` info, `-u` user mode. Check its README for the current options.
Whole-image flashing with `sonixflasher -f` is convenient but is **not** verified page by page; this repo's tool is for the careful case.

### 4.2 pagescan (this repo)

[`tools/pagescan.c`](../tools/pagescan.c) is built on SonixFlasherC sources and sends only four ISP commands: CMD 1 (info), CMD 5 (program one page),
CMD 6 (whole-ROM checksum) and CMD 7 (return to user mode). The code for CMD 3 and CMD 4 is absent.

Build: copy `pagescan.c` into SonixFlasherC's `src/` and add it to the Makefile as a second executable that links the same objects used by `sonixflasher`
(`device.c`, `hid_io.c`, `usb_device_libusb.c`, `chip.c`, `mem.c`, `log.c`). The tool's header comment lists exactly which files it needs.

Modes: `info [--save]`, `validate [PAGE]` (destroys that page; skip it on a real recovery), `write-file FILE START END_EXCL`, `user-mode`.
Guards worth knowing: `--yes` and `--expect-checksum 0xNNNN` are mandatory for writes, a log is mandatory, and the first anomaly aborts without retrying the write.
The default write window is small; real image writes outside it need `--allow-other-range`, and a chip still at CS1 needs `--allow-cs-nonzero`
(that flag only means "proceed", it does not change the security level).
Exit codes: `0` ok, `1` precondition, `2` usage, `3` refused, `4` failed write (flash state uncertain), `5` mass-erase signature, `6` checksum-model violation.

The tool refuses VID/PID other than `0c45:7040` unless `--allow-other-id` is given. In one logged run the ISP answered on `0c45:8006`
(see [logs/example-single-page-write.log](../logs/example-single-page-write.log)); always run `info` first and read the chip line before writing.

### 4.3 sonix_dumper and an ST-Link (for backups)

[SonixQMK/sonix_dumper](https://github.com/SonixQMK/sonix_dumper) dumps the flash over SWD using OpenOCD and an ST-Link, even with code protection on. It needs
the `SWCLK`, `SWDIO`, `GND` (and `BOOT`/`VCC` as its README describes) pads. This is how you should have a backup before you start experimenting.
It requires opening the keyboard; SWD is not reachable over USB.

## 5. Read-only information

With the board in ISP mode:

```bash
./pagescan info --save record.txt
```

Expected output for this chip family: `chip: SN32F24XB`, `pages: 1024`, `cs_word: 0x5a5a (CS1)`, a stable checksum from two reads and identical firmware replies
(see [logs/isp-info.txt](../logs/isp-info.txt)). If the checksum is not stable, something is still writing flash; replug and retry.

## 6. The checksum oracle (how to verify without a read command)

The ISP has **no command to read the flash back** and CS1 blocks other access. What it offers is CMD 6: the whole-ROM checksum, which this tool models as the
16-bit sum of all little-endian 16-bit words in the 64 KB ROM (so a blank, all-`0xFF` ROM reads `0x8000`, an all-zero ROM `0x0000`).

Consequences:

1. **Stability.** Two CMD 6 reads in a row must agree when nothing is writing. If they do not, the running firmware is rewriting its own flash (for example
   saved light state). Re-read immediately before a write and retry.
2. **Idempotence.** Writing a page with the content it already has leaves the checksum unchanged.
3. **Delta = old content fingerprint.** After a single-page write of known content `N`, `checksum_after - checksum_before (mod 2^16) = sum(N) - sum(old)`.
   Since you know `sum(N)`, you learn `sum(old)`, the word-sum of the page that was there. This is the only information the ISP ever gives about existing flash.
4. **Expected value.** Before every page write compute what the checksum should become and compare. This turns every write into a checked write.
5. **Mass-erase signatures.** A checksum of `0x0000` or `0x8000` after a single-page write, or a result equal to "this page alone", means the chip was wiped. The tool exits with code 5.
   Compute the expected value before panicking: in one case a value that looked like total erase was a numeric coincidence (the expected checksum happened to equal "page + all `0xFF`").
6. The checksum can end up `+1` from the tool's idempotence check page; account for it when comparing with the image's own sum.

## 7. Flash page by page

```bash
# 1) record state
./pagescan info --save before.txt
# 2) compute the expected sha256 of the range and the current checksum, then write a small range
./pagescan --yes --allow-cs-nonzero --allow-other-range --expect-checksum 0xXXXX \
           --log write-first.log write-file image.bin 235 236
# 3) re-read the checksum; it must equal the model's prediction
./pagescan info
# 4) repeat for the next range, always passing the CURRENT checksum
# 5) when done, start the firmware without writing anything
./pagescan user-mode
```

Page `N` covers bytes `N*64 .. N*64+63` of the 65536-byte image. A full image is pages `0..1023`; vector table and reset code live at the start, so write the whole used range,
then verify, then `user-mode`. The tool's log (`isp-*.log`) records every command, reply and checksum; keep them.

If the image has a lot of `0xFF` pages beyond its end you can skip them only when you know the target flash there is already blank; otherwise write them.

## 8. Sibling firmwares (when you have no original)

Keyboards sharing the chip family often share most of their code. A sibling image gives you a working USB stack, scan loop and lighting driver; you then fit the matrix.

1. Collect candidates from the [SonixQMK Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database) (`stockFWs/240B`) and from vendor updater
   tools (some embed the image). Check: 65536 bytes, initial stack pointer `0x2000xxxx`, odd reset vector.
2. Compare code families by sharing 24-byte windows of code (the method behind [siblings.md](siblings.md)), then compare the matrix pins and polarity in each (GPIO init,
   column select switch, row read).
3. Rank by pin overlap with your PCB; flash one at a time, test, record. In this case: RK918 and EK3104 gave lights and no keys, EK308 gave ghost keys, GM108 typed but
   avalanched, and EK361W was the best base (see the table in the [README](../README.md)).
4. Do **not** commit firmware images to a public repo. Keep SHA-256 hashes and patch diffs instead (see [`patches/`](../patches/ek361w-patches.json)).

## 9. Finding the matrix pins with discovery maps

When a sibling firmware scans the wrong pins or too few columns:

1. **Disassemble** the image (Cortex-M0 Thumb; `clang` + `objdump -d --triple=thumbv6m`). Find the GPIO init (writes to the port bases `0x40044000` P0, `0x40046000` P1,
   `0x40048000` P2, `0x4004A000` P3), the column-select routine (a switch on the column index driving one pin), the row read and the scan-loop limit. Register layout used in this analysis:
   DATA `+0x00`, MODE `+0x04` (1 = output), CFG `+0x08`, BSET `+0x24`, BCLR `+0x28`.
2. **Count columns and rows** from the loop limits, then extend them (here the scan loop limit `cmp r0,#0xe` was raised to 21).
3. **Discovery map:** write into the firmware's key table a distinct HID usage for every scanned cell (for example `a..z`, then `1..9`) and flash it. Press every physical key
   and note the character that appears. That gives `(column, row)` for each key. See the table of the v2 map in [patch-notes.md](patch-notes.md).
4. **Final map:** replace the discovery letters with the real keys. Cells that type nothing are unscanned columns, wrong pins or wrong polarity.
5. **Fail closed** when you are unsure of a pin: read it a few times, and disable it if it looks stuck high, as v4c does for row 0 (a stuck-high row would phantom-press a whole row).
6. Static decode of the **RGB driver** can be cross-checked against published QMK configs for the same family ([rgb-wiring.md](rgb-wiring.md), [closest-boards.md](closest-boards.md)).

## 10. Patching safely

- One change per image; write down the 64-byte pages touched (`patches/ek361w-patches.json` shows the format) so you only rewrite those pages.
- Relocate tables to free flash instead of overlaying live data; check every literal-pool reference before moving.
- Keep a known-good image for rollback and make sure you can re-enter the ISP without opening the keyboard (section 11).
- Test with the screen locked.

## 11. Re-entering the ISP without the BOOT pad

When a sibling firmware that supports the vendor "HFD" reboot is running: `sonixflasher -v 0c45/8006 -r hfd -i`. This reboots into the ROM ISP (`0c45:7040`)
and prints info. It saved most of the `BOOT` shorts in this recovery.

Be aware: the experimental SonixQMK build hung when asked to do this, because it waited inside an interrupt. A hung firmware only recovers by unplugging and replugging the cable;
then use Fn+Esc, Esc held at plug-in or the `BOOT` pad to get back in.

## 12. Prevention: back up before you experiment

1. Open the keyboard, locate `BOOT`, `SWCLK`, `SWDIO`, `GND` (and `VCC`) pads.
2. Connect an ST-Link and run [sonix_dumper](https://github.com/SonixQMK/sonix_dumper) for your chip. Save the 64 KB image **and its SHA-256**.
3. Only then experiment with vendor commands or custom firmware. With a dump on disk, the recovery is "flash it back".
4. Never send `04 xx` feature reports to a working keyboard to see what happens. Static analysis of the vendor driver first.

## 13. Glossary

- **ISP**: in-system programming. For SONiX, the mask-ROM USB bootloader at `0c45:7040`.
- **CS0 / CS1**: code security levels. CS1 blocks reading flash; lowering to CS0 erases the chip.
- **CMD 1 / 3 / 4 / 5 / 6 / 7**: ISP commands: info, set security level, enable erase, enable program (page), checksum, return to user mode.
- **Page**: 64 bytes of flash, the write unit here (1024 pages = 64 KB).
- **Sibling firmware**: an image from another keyboard on the same chip family.
- **Oracle**: using the whole-ROM checksum to verify writes without reading.
- **BOOT pad**: a PCB pad that, when grounded at power-up, forces the ROM bootloader.
- **SWD**: two-wire debug interface (SWCLK, SWDIO); needs an ST-Link; can dump flash even under CS1 with sonix_dumper.
- **OEM / vendor protocol**: 64-byte HID feature reports starting `04 xx` used by the vendor software for lighting, keys and settings; see [vendor-driver-protocol.md](vendor-driver-protocol.md).
- **Matrix**: the row/column grid of switches scanned by the firmware.
- **Discovery map**: a key table with a unique letter per scanned cell, used to learn the wiring.

## 14. FAQ

**Is the keyboard really dead if it does not type?** Often not. Check for `0c45:7040`. The ROM is untouched; only the user firmware is gone or broken.

**Can I recover my original firmware from the chip?** Not over the ISP (no read command, CS1). Only SWD with sonix_dumper can read it, and only if the flash still holds it.

**Does the vendor Windows driver "Recover" button fix it?** No. It copies a template database and re-sends the profile through the normal OEM protocol, which needs a running firmware.
There is no firmware image or ISP command in that driver ([vendor-driver-protocol.md](vendor-driver-protocol.md), sections 1 and 9).

**Which sibling should I try first?** The one whose matrix pins match yours. See [siblings.md](siblings.md). Expect to patch the scan code anyway.

**My keyboard types random characters after flashing.** Wrong matrix. Unplug, re-enter the ISP and write a firmware or patch that scans the right pins.

**Can I use SonixQMK instead?** Yes, if the matrix is known; [`qmk/alnilam/`](../qmk/alnilam) is an unverified attempt for this board, with the RGB wiring uncertainty documented.

**Why not just use `sonixflasher -f image.bin`?** You can, if you trust the image. The per-page tool exists because without a read command you otherwise cannot tell whether a write landed.

## 15. Legal and safety notes

- Reverse engineering for interoperability and repair; no vendor code, firmware images or assets are distributed here. Obtain firmware from the manufacturer or public databases and respect their licenses.
- Flashing can render a device unusable and may void warranty. Nothing here is endorsed by SONiX or any keyboard maker. Use at your own risk; provided as-is under GPL-3.0 ([LICENSE](../LICENSE)).
- Do not publish your own serial numbers or other personal identifiers in logs or issues; the tools here print none of them, but check anyway.
- SWD work involves opening the device and handling bare PCBs: disconnect USB before attaching probes and follow ESD precautions.
