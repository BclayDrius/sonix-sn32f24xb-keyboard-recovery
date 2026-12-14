# VSG Alnilam (VG-KM983) vendor driver: protocol recovered by static analysis

Scope: read-only static analysis of the vendor "SONiX GamingForce" Windows driver package. Nothing in this
document was sent to, or read from, any USB device. Every step is labelled VERIFIED (disassembly/data I read,
with address) or HYPOTHESIS (inference, not proven by the files).

Conventions: addresses are PE virtual addresses inside the named DLL (image base 0x10000000, x86). Block files
are the DLLs/resources carved from the driver installer; SHA-256 of the ones that matter:

| block | role | sha256 |
|---|---|---|
| blk0056.bin | GamingKeyboardWriter.dll for 0C45:8006 (1,680,384 B) | 5cc8275852df3e4b78b3204fd683c3e773fbd1a16309faf891b4d8129988e50a |
| blk0057.bin | same code, build for 0C45:7A04 | bbc6a1c44f523a423447f052ee40938454032b6ceb16667432a9b1c7dbe29547 |
| blk0042.bin | SonixHidDll.dll (HID transport, 204,800 B) | c7e129af90ef793e362650384088945bcdbff08d6fdf434e0f73990b3922ef87 |
| blk0052.bin | GamingKeyboardMain.dll (UI, Recover button) | de3944258f63785cc110cf6904f539b93d489b10593b852fc7baaddea44e5157 |
| blk0053.bin | GamingKeyboardPersister.dll | 20a561a35fd144667766c6455c8f4baf791ea3e6d87d0a52893495a44012d862 |
| blk0054.bin | GamingKeyboardProfile.dll | defb7c66d7f4fcbb9367c48174b3447c898b2832ae3ae1be73b683ec0c1ee5e6 |
| blk0050.bin | plugin config XML (writer settings, defaults) | d2bd91eca5ad4e109a4d29844a5824701dbb7e2baaf9e2b95a365d3a4ba173f4 |
| blk0390.bin | `RecoverSetting\GK\GamingKeyboard.gkdb` default template DB (SQLite, 101,376 B) | 85dcd772e9a26c7f25fa916f1e714be5d86517c020448a5ca6b0be28ef44186e |

## 1. Bottom line

1. VERIFIED: the driver contains NO firmware image, NO ISP/bootloader command, NO explicit flash-erase or
   format command, and never talks to 0C45:7040. It only speaks the application-mode OEM protocol over HID
   Feature reports, and that protocol needs a live firmware main loop that ACKs.
2. VERIFIED: "Reset to factory default" (SKIN_DIALOG_1) and "Recover" are host-side operations: they copy a
   template SQLite DB over the user DB and then re-send the profile through the same normal bulk writes.
   There is no "format config area" opcode.
3. VERIFIED: the full vendor write sequence, the framing, the checksum, the retry/timing rules, and the
   payload layouts for key table (04 11), system settings (04 17) and the light-record format are recovered
   below. Two payload regions cannot be completed byte-exact from static analysis (see section 8).
4. HYPOTHESIS: because each bulk header makes the firmware erase its target flash page(s) implicitly and the
   host then streams the data, an interrupted/partial write (e.g. `04 11` followed by only 9 packets, no
   10th packet with the AA 55 trailer, no `04 02` checksum) can leave a config page erased or invalid. That
   is a plausible reason the main loop stopped answering. Cannot be proven from the driver.
5. Implication: this driver cannot revive a keyboard whose firmware does not ACK. It is useful (a) to build a
   correct "default profile" payload to re-write once any firmware is running again, and (b) to know that the
   only way to get a firmware image is outside this package (see recommended actions in the final report).

## 2. Transport (VERIFIED)

- blk0042 exports FindDeviceWithID 0x10001030, HIDReportOut 0x100015f0, HIDReportIn 0x10001720,
  HIDReportIn2 0x10001820 and imports HidD_SetFeature / HidD_GetFeature (import table).
- The writer (blk0056) loads `\bin\GK\SonixHidDll.dll`, resolves those four names, stores them in the object
  (this+0x64 = HIDReportOut, this+0x68 = HIDReportIn). Calls look like `HIDReportOut(0, buf, 0x40)` and
  `HIDReportIn(0, buf, 0x40)` (e.g. handshake at 0x100030a4..0x1000314c).
- So each command is one 64-byte payload sent as a HID Feature report (report ID 0, i.e. 65 bytes on the wire),
  and replies are read back with GetFeature. ACK convention: byte[3] of the 64-byte reply == 0x01
  (`cmp byte ptr [ebp-0x89], 1` at 0x1000698a; `cmp byte ptr [esp+0x73], 1` at 0x1000314e).
- Target PID: blk0056 is built for 0C45:8006 (matches this keyboard's normal id). blk0057 is 0C45:7A04, blk0028
  is 0C45:7A05; code is identical, only resources differ.
- Writer settings come from blk0050 `GK::I_PbGamingKeyboardWriter`: MemoryType=1 (Flash, comment says 0:EEPROM
  1:Flash), CommandDelayTime=15 ms, ToolType=1 (comment: 0 Gaming Force, 1 Gaming Force Z),
  DeviceArrivalDelayTime=1000 ms, LightBrightnessLevel = 1..16, LightFrequencyLevel = 1..16, ColorMappings
  all commented out (identity), EnableLightingMode = LightingMode_1..19 plus OwnerDrawMode.

## 3. Command table (all 64-byte payloads, byte0 = 0x04)

| cmd | meaning | status | evidence |
|---|---|---|---|
| `04 E0` | handshake, up to 3 attempts, 100 ms between, waits for ACK | VERIFIED | writer 0x10003060 (dword 0xe004 at 0x1000308f, loop cmp 3 at 0x10003166) |
| `04 AB` | host-verifies-device challenge (see 3.1) | VERIFIED | writer 0x100031a0; header global 0x1016e5d8 |
| `04 02` | read back u32 at reply[4..7]; also used as end-of-bulk checksum command | VERIFIED | 0x100039a0 (CHK02), 0x10003550 (RD4) |
| `04 05` | read 128-byte device info block, count=2 packets, checksum-verified | VERIFIED | 0x10003af0 READ05, header global 0x1016e5d0 |
| `04 18` / `04 19` | session begin / end, both ACKed | VERIFIED | 0x10003700, header globals 0x1016e5e0/0x1016e5e8 |
| `04 F1` | "initial command" (bytes `04 F1 00 ...`), no reply read | VERIFIED bytes (dword 0xf104 at 0x1000360b), HYPOTHESIS name (matches WRITE_PROFILE_6 "write initial command failed") | 0x100035e0 |
| `04 F0` | "exit command" (bytes `04 F0 00 ...`), no reply read | VERIFIED bytes (dword 0xf004 at 0x1000367b), HYPOTHESIS name (WRITE_PROFILE_7) | 0x10003650 |
| `04 11` | bulk write type 0: key table | VERIFIED | header global 0x1016e5b0 |
| `04 13` | bulk write type 1: lighting (+ per-key colours) | VERIFIED | 0x1016e5b8 |
| `04 15` | bulk write type 2: macros | VERIFIED | 0x1016e5c0 |
| `04 17` | bulk write type 3: system settings / gaming mode | VERIFIED | 0x1016e5c8 |

The header globals at 0x1016e5b0..0x1016e5ec are 8-byte records `04 XX 00 00 00 00 00 00` (read directly from
blk0056). Writer object vtable base 0x1014d8a4: +0x24 open/ensure-device 0x10002de0, +0x28 handshake
0x10003060, +0x2c RD4 0x10003550, +0x30 F1 0x100035e0, +0x34 F0 0x10003650, +0x38 RUNSEQ 0x100036c0,
+0x3c type-0 writer 0x10003da0, +0x40 type-1 writer 0x10003ec0, +0x44 type-3 writer 0x10004150, +0x48 type-2
writer 0x10004240, +0x4c AUTH 0x100031a0, +0x50 session 0x10003700.

### 3.1 AUTH (`04 AB`), VERIFIED at 0x100031a0

Host sends 64 random bytes B under header `04 AB`, then reads the device's answer with `04 02`. Expected value:

    K = ( ((B[0x0c] + B[0x03]) & 0xff) << 24
        | ((B[0x3f] * 8)       & 0xff) << 16
        | ((B[0x06] - B[0x0d]) & 0xff) <<  8
        |  (B[0x24] & 0xa5) )  XOR 0x54711688

The host checks the device (anti-clone check). Every writer (types 0, 1, 3, 2) calls AUTH (vtable +0x4c) right
after the open check (+0x24) and refuses to proceed if it fails (see 0x10003ef4..0x10003f1c). Whether the
firmware itself refuses writes without a prior AUTH is HYPOTHESIS (the driver only proves the host-side gate).

## 4. Bulk-write framing (VERIFIED, writer 0x10006890)

Signature: `bulk(this, buf, len, type)`; `type` indexes a jump table at 0x10006c08 selecting header 0x1016e5b0
(0), 0x1016e5b8 (1), 0x1016e5c0 (2), 0x1016e5c8 (3). Steps:

1. Build header packet: 64 zero bytes with bytes 0..7 = the 8-byte header record, and a little-endian u16 at
   bytes 8..9 = ceil(len / 64) (`add esi,0x3f; shr esi,6; mov word [ebp-0x44],si`, 0x10006944..0x10006959).
2. Send header via HIDReportOut, then wait the header delay (0x10006c20): if MemoryType (this+0x104) == 0 the
   delay is CommandDelayTime (this+0x108 = 15 ms); if MemoryType is Flash the delay is
   `ceil(len/512) * 35` ms (`add edi,0x1ff; shr edi,9; imul edi,edi,0x23`, 0x10006909..0x10006912). That
   long delay is where the firmware does its (implicit) flash erase (HYPOTHESIS about the mechanism; the
   35 ms/512 B scaling is VERIFIED).
3. Read the header ACK with HIDReportIn; require reply byte[3] == 1; retry the header up to 5 times
   (`cmp eax,5; jl` at 0x100069a0).
4. Stream `ceil(len/64)` raw 64-byte data packets via HIDReportOut, delay CommandDelayTime (15 ms) after each
   (loop from 0x100069dc), while accumulating a u32 sum of every byte sent (byte-sum loop at 0x10006a20).
5. Send `04 02` with the checksum and require the device's ACK (end of the function after the loop).
   HYPOTHESIS: the exact placement of the checksum inside the `04 02` packet (offset 4..7 little-endian, as the
   AJAZZ capture in PROTOCOL-ajazzctl.md also shows); I read the sum being accumulated but did not re-verify
   the final packet layout byte by byte.

Each writer wraps the bulk call in a mutex (WaitForSingleObject at [0x10123410], ReleaseMutex [0x1012340c]).

## 5. Vendor write sequence (VERIFIED, RUNSEQ 0x100036c0)

    type0 = vtbl+0x3c   (key table,   04 11)
    type1 = vtbl+0x40(arg=1) (lighting, 04 13) ; with arg=1 it then sends F0 (vtbl+0x34, 0x10004111..0x1000411c)
    type3 = vtbl+0x44   (system/gaming mode, 04 17)
    type2 = vtbl+0x48(0,0) (macros, 04 15)

Each step aborts the sequence on non-zero return. Failure codes returned: type 0 -> 1 (0x10003dce), type 1 -> 2
(0x10003ef6), type 2 -> 4 (0x100042f2); type 3 presumably 3 (not re-checked). HYPOTHESIS: the Main DLL maps these to the
WRITE_PROFILE_* messages in blk0350 (macro data, mouse-key data, memory data, no left-button profile, active
profile, initial command, exit command, light data); the mapping itself was not traced.
Main DLL call sites: write-all at blk0052 0x10009471, 0x1000aeec, 0x10015ac7, 0x1001c439 (via this+0x84
vtbl+0x38); lighting-only at 0x1000ce06, 0x10018f4a (vtbl+0x40, arg 1); key-table-only at 0x10020f83
(vtbl+0x3c); gaming-mode write at 0x1000affd, 0x1000bb05 (vtbl+0x44, error text GAMINGMODE_UI_0).
A complete "download" therefore does: [open/ensure device] AUTH `04 AB`, bulk 04 11, AUTH, bulk 04 13, `04 F0`,
AUTH, bulk 04 17, AUTH, bulk 04 15 (each bulk = header, ACK, N data packets, `04 02`).
(HYPOTHESIS: where `04 E0`, `04 F1`, `04 18/19` sit relative to this; they are separate vtable slots called from
the Main DLL/ctor flow, not from RUNSEQ.)

## 6. Payload layouts

### 6.1 Type 0, key table (`04 11`): length 0x280 = 640 B = 10 packets. VERIFIED (0x10003e04, 0x10003e75)

- Builder 0x10004530. 144 keys (8 rows x 18 columns) x 4 bytes = 576 B (9 packets), then a 64-byte tail packet.
- Last two bytes of the 640 B buffer (offset 0x27e, 0x27f) = `AA 55` (`mov word [eax+0x27e], 0x55aa`, 0x10004eb2).
- Per-key record: `[02, modifier mask, HID usage, 00]` taken from a VK-indexed 6-byte-record table at 0x1016dd98
  (second table 0x1016e14c). Default key definition is "0?0" for all 432 rows of KeyCustomization in the
  default DB (3 profiles x 144 keys), which maps to all-zero key bytes (the BSS read at 0x10174b70 is zero).
- DEFAULT type-0 payload: 576 zero bytes + 62 zero bytes + `AA 55` (VERIFIED for the zero keys and the AA 55
  position; HYPOTHESIS that 0x00 key = "no override, firmware uses its built-in map").
- This matches the probe the user sent (`04 11` + 9 packets): same type, one packet short of a complete write
  and without the trailer. HYPOTHESIS only.

### 6.2 Type 3, system settings (`04 17`): length 0x40 = 1 packet. VERIFIED (0x10004150..0x10004213, builder 0x10006000)

| byte | content | default |
|---|---|---|
| 0 | BindHotKeyIndex; value > 9 is clamped to 0x0A (`cmp eax,9; jbe; mov eax,0xA`) | profile BindHotKeyIndex = -1, so 0x0A |
| 1 | IsGamingModeEnabled (0/1) | 0 |
| 2..4 | three gaming-mode flags, only filled when byte1 != 0 (DisableAltF4/AltTab/WinKey in blk0050: all "0") | 00 00 00 |
| 5..0x3d | zero | 0 |
| 0x3e..0x3f | `AA 55` (`mov word [edi+0x3e], 0x55aa`) | AA 55 |

Default packet: `0A 00 00 00 00 00 ... 00 AA 55`. Getter slots confirmed in blk0054 (S_ProfileSummary vtable
0x10157814: +0x14 IsGamingModeEnabled, +0x1c BindHotKeyIndex). The order of the three bytes 2..4 relative to
Alt+F4/Alt+Tab/Win is HYPOTHESIS (they are 0 anyway in the default).

### 6.3 Type 1, lighting (`04 13`), ToolType=1 path. VERIFIED structure, partly HYPOTHESIS content

- Writer 0x10003ec0 selects on this+0x10c: ToolType 0 -> builder 0x10004f70, length `(n+10)*64`; ToolType 1
  (this keyboard's config) -> builder 0x10005190, length 0x480 = 1152 B = 18 packets (0x10004036).
- Copy layout into the 0x480 buffer (0x10004055..0x100040d3): 0x200 B (32 x 16-byte lighting records) at
  +0x000; 0x240 B (144 x 4-byte per-key colour entries) at +0x200; 16 more bytes at +0x440; remaining 0x30 B
  zero (HYPOTHESIS that the tail is the AA 55-terminated summary record, see below).
- Lighting record (16 B), function 0x10005ed0, VERIFIED field by field:

      +0x00 = mode - 8              (DB modes 9..40 -> 1..32)
      +0x01 = colour byte 0 (low)   \  colour integer from Color1 (ColorMappings empty -> identity)
      +0x02 = colour byte 1         |  default Color1 = 16711680 = 0xFF0000 -> 00 00 FF
      +0x03 = colour byte 2 (high)  /
      +0x04..+0x07 = 0
      +0x08 = IsFullColor
      +0x09 = BrightnessTable[Brightness]   (table = blk0050 LightBrightnessLevel 1..16, index into it)
      +0x0A = FrequencyTable[Frequency]     (table = LightFrequencyLevel 1..16)
      +0x0B = Direction
      +0x0C..+0x0D = 0
      +0x0E..+0x0F = AA 55

  Getter output order (this = KeyLight object, vtbl slot used at 0x10005f1b): Direction, Frequency, Brightness,
  Color1, Color2, IsFullColor, which matches the DB column order; Color2 is fetched but not written into the
  record. Default DB values (blk0390 KeyLightGeneral, 96 rows = 3 profiles x modes 9..40): Direction 0,
  Frequency 11, Brightness 15, Color1 = Color2 = 16711680, IsFullColor 1 only for mode 19. Therefore a default
  record is e.g. `[mode-8, 00 00 FF, 0 0 0 0, IsFull, 0x10, 0x0C, 00, 00 00, AA 55]`.
  VERIFIED consequence: the vendor tool never sends brightness 0; the lowest level is 1 (table is 1..16).
  This agrees with the repo's firmware-rejects-brightness-0 finding.
- Per-key colour region (OwnerDraw), function 0x10005db0: for each of 8 x 18 keys writes 4 bytes
  `[0x80, c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff]` where c comes from a colour map; the default DB has
  KeyLightCustomization Color = 0 for all 144 keys x 3 profiles, so the expected default is `80 00 00 00` x 144
  (HYPOTHESIS for keys absent from the colour map, I did not resolve the not-found branch at 0x10005e39).
  A trailing record `[0x80 ... +0x09 = brightness ... +0x0E..0F = AA 55]` follows (VERIFIED at 0x10005e88..0x10005ea7;
  brightness there = BrightnessTable[KeyLightCustomizationSummary.Brightness], default 15 -> 0x10).
- NOT recovered: which 32 modes/profile feed the 32 records (inner loop bound 0x20 verified at 0x10005278, the
  profile selection of the outer loop was not traced) and staging bytes 0x200..0x63f, which the writer does not
  send. Cross-check: PROTOCOL-ajazzctl.md documents the same 16-byte record with AA 55 in a sibling Sonix OEM
  firmware.

### 6.4 Type 2, macros (`04 15`). VERIFIED structure, size for zero macros is HYPOTHESIS

- Writer 0x10004240, builder 0x10006090. The payload starts with a 0x190 = 400-byte table (100 entries x 4 B:
  macro offset, or 0xFFFFFFFF for an empty macro, `mov [..+4*edi],0xffffffff` at 0x10006122) followed by macro
  bodies (8-byte step descriptors converted to 4-byte device steps: `[usage, flags]` as in 0x100043b0..0x1000440f).
- Length sent = `((payloadLen + 0x3f) & ~0x3f) + 0x40`: the payload rounded up to 64 plus one trailer packet whose
  bytes 0x3e..0x3f are `AA 55` (`mov word [esp+0x66], 0x55aa`, 0x1000449f; write call at 0x100044c0..0x100044cb
  with type 2).
- Default DB has 0 macros (MacroSummary and MacroStep empty; FWMacroSummary = 100 empty rows). HYPOTHESIS: the
  default write is a 400-byte table (all 0xFF.. or all zero, depending on whether the 100 empty slots are
  iterated, not resolved) padded to 448 B plus the AA 55 trailer = 512 B = 8 packets.
- Capacity check: `(b[0x72] << 8 | b[0x71]) << 6 >= payloadLen` against a limit read from the device info
  block (0x10004439..0x10004449), error WRITE_PROFILE_1 / "macro data length out of range".

## 7. Factory reset / Recover flow (blk0052, VERIFIED unless marked)

- Strings: `GK::ID_ME_BTN_Recover` 0x1018dc04; confirm dialog SKIN_DIALOG_1 = "Are you sure you want to reset to
  factory default settings?" (blk0350 English; Chinese 确定要恢复出厂设置?). Handler at 0x100254f0 shows the dialog;
  on Yes it calls 0x10025760 (call at 0x10025539).
- 0x10025760: `CopyFileW(src, dst)` at 0x100257cc (IAT 0x1015e42c) with the paths from two getters on the config
  object (+0x50, +0x54). The config keys are `DefaultDBFile` (0x1018fef4) and `DBFile` (0x1018fee4); the
  template is blk0390 `RecoverSetting\GK\GamingKeyboard.gkdb` (HYPOTHESIS that getter +0x50 is DefaultDBFile and
  +0x54 is DBFile). Then it reloads persister/profile/macro objects (this+0xa8, +0xa0, +0xac vtbl +0x1c/+0x2c),
  posts window message 0x407 to refresh the UI, and calls a vtbl +0x38 on this+0xa4 (HYPOTHESIS: the "apply all
  to device" action, i.e. the same RUNSEQ as section 5).
- No other CopyFile/DeleteFile site relates to the device. There is no code path that sends an erase,
  "format", "reset to factory" or bootloader opcode to the keyboard. The only 0x04xx opcodes in the writer are
  those in section 3.
- Default template DB content (blk0390, read-only with sqlite): Profiles Profile0/1/2, Profile0 IsActive=1,
  KeyLightMode 19 (Profile0) / 9 (Profile1,2), BindHotKeyIndex -1; KeyCustomization 432 rows all "0?0"; KeyLight*
  as in 6.3; GamingMode all 0; MacroSummary empty.

## 8. What could not be completed byte-exact (explicit gaps)

1. Type-1 region +0x200..+0x43f beyond the "all keys off" HYPOTHESIS, and which 32 mode records are emitted.
2. Type-2 default length and filler (zero vs 0xFFFFFFFF table).
3. Whether the firmware requires the `04 AB` exchange or the `04 18/04 19` session before accepting a bulk
   write (host-side gating verified, firmware-side unknown).
4. Flash addresses of the config pages inside the 64 KB flash. The driver addresses data only by command type;
   page addresses live in the firmware, not in the driver.
5. Whether the firmware stores bulk payloads verbatim in flash (needed if one wanted to pre-compute the
   config pages and write them through the ISP bootloader instead).

Because of (1), (2), (4) and (5) I did not write out a full hex "default profile" blob; inventing the unknown
parts would be unsafe. Sections 6.1 and 6.2 are complete and byte-exact for the default profile; 6.3 is exact
for the 16-byte records and the framing; 6.4 is exact for the framing.

## 9. Does any DLL contain firmware or ISP commands? (VERIFIED negative)

- Searched strings/imports of blk0042, 0050, 0052, 0053, 0054, 0055, 0056, 0057, 0010, 0051, 0392 and the
  resource blocks: no firmware image (the large blobs are PNG skins, a serialized lighting preset archive blk0061
  and the SQLite template), no `.bin/.hex/.fw` payloads, no Sonix bootloader command names, no 0C45:7040 or
  `SN32` ISP code, no erase/program/verify opcodes. The writer's only erase-like behaviour is the long
  `ceil(len/512)*35 ms` delay after each bulk header (section 4).
- The ISP side of this device is known only from the SonixFlasherC analysis earlier in this investigation (erase
  pages, program, get-checksum of whole flash, return to user mode; no read command), not from the driver.
