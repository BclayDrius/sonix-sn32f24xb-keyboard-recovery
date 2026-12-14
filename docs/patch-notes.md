# donor-ek361w.bin numpad analysis and patch (static only, NOTHING flashed or probed)

Tools: clang/objdump (thumbv6m) on the raw image, base 0. No hardware access. GPIO register layout assumed from
SN32F240B (DATA +0x00, MODE +0x04 (1=output), CFG +0x08, BSET +0x24, BCLR +0x28); this matches how the code uses them
(VERIFIED by usage pattern, not by datasheet).

## Verified in the disassembly (ek361w)
- GPIO init at 0x5B28: P1 DATA=0x0FFF, P1 MODE=0xFFFF (all output). So P1.9, P1.10, P1.11 are outputs driven HIGH
  from boot. P0 DATA=0xFF3E MODE=0x7FF9; P2 MODE=0x7FFE; P3 MODE=0x0078.
- Column select 0x391A: switch with 21 cases (table at 0x3926). Case n drives column n high with BSET:
  cols 0-7 = P0.8..P0.15, cols 8-20 = P1.0..P1.12.
- Row read 0x3AE6: calls 0x3ACA (columns -> output), 0x3AAE (idle: clear DATA of P0.15:8 and P1.8:0 only!), selects
  column [0x20000133], delay, reads P3.11..P3.7 as row bits 1..5 (high = pressed). Row bit0 (F row) is NOT read here.
  Called from the timer ISR path (vector 32 = 0x5BAF -> 0x5988 -> 0x3AE6), so scan and LED code do not interleave.
- Scan loop limit: 0x38D8 `cmp r0,#0xe` = only columns 0..13 are scanned (state array 0x20000298 is exactly 14 bytes,
  next RAM variable is at 0x200002A6). Second consumer 0x1A86 uses `cmp #0x11` (17).
- Built-in key map at 0x66DA is 8 bytes per column; columns 0..13 filled, bytes 0x674A..0x6781 (56 = 7 cols x 8) are
  ZERO, i.e. columns 14..20 have no key codes in this firmware.
- ek3104 uses a different pin map and polarity (cols P0.0-14, P1.0-5 driven LOW, rows P2.15 + P3.7-11 active low;
  scan loop 21 columns at 0x26D0..0x2920). Its pins therefore cannot be copied into ek361w.

## Diagnosis (HYPOTHESIS, consistent with all evidence but not provable without hardware)
Numpad columns are the unscanned/undriven ones. P1.9-P1.11 stay HIGH forever (init DATA=0xFFF, idle clear 0x3AAE only
covers P1 bits 0-8). Pressing a numpad key connects an always-high column to a row, so that row reads pressed in
every scanned column -> a whole row of letters ("fghjkl..." = home row). Numpad keys also never produce numpad codes
because columns 14..20 are not scanned and have no map entries.

## Patch written: sfc-extra/patched-ek361w.bin (65536 bytes, code region only)
| offset | old | new | reason |
|---|---|---|---|
| 0x3AC1 | 0A | 0B | `lsrs r0,r0,#9` -> `#13` in idle routine 0x3AAE |
| 0x3AC3 | 02 | 03 | `lsls r0,r0,#9` -> `#13` (P1 DATA bits 0-12 cleared instead of 0-8) |

Effect (expected): P1.9-P1.12 are driven low at every row read, so a numpad press can no longer paint a home-row
fragment. Only a ghost-suppression patch. It does NOT make the numpad type.

## Why a working numpad is not produced
Needs all of: scan limit 0x38D8 0x0E->0x15 (and 0x1A86), state array moved/enlarged (14 bytes, next var overlaps),
key codes written into 0x674A..0x6781 for physical (column,row) positions that are not recoverable from any file
(ek3104 tables are index/LED tables, different wiring), and row bit0 / F-row read is absent in 0x3AE6 (the reported
"F row works" does not match this code; unexplained). Guessing the numpad matrix would type wrong keys. Numpad LEDs:
P1.9-P1.12 are PWM-driven in 0x5660 area (BSET/BCLR 0x200..0x1000); not analysed further.

## Risks / confidence
- Patch correctness at instruction level: certain (disassembly checked). Fixes ghosting: medium-low (depends on the
  numpad columns being P1.9-11). Makes numpad work: no.
- Unknown: whether SONiX bootloader checks a whole-image checksum (none visible in config region 0x9000; sums of the
  donors do not appear there).
- Pins P1.9-12 are already outputs in stock code; driving them low adds no new electrical risk.

---
# v2 (patched-ek361w-v2.bin): 21-column scan + discovery key map. Static analysis only, nothing flashed.

Image: `sfc-extra/patched-ek361w-v2.bin`, 65536 B, built on
patched-ek361w.bin by `re/build2.py`. Disassembly of every changed
site re-checked with objdump.

## What I found about the scan/key path (VERIFIED in disassembly)
- Raw HID map `0x66DA`: index = column*8 + rowbit, used at 0x3812 after the scan (column loop 0x3850). The slots for
  columns 14..20 (0x674A..0x6781, 56 B) were zero, so the vendor layout is a 21x8 map with 14 columns populated.
- A SECOND table pair is used only by the lighting-effect hook 0x3374 (called before the HID path): index->(col,row)
  table at 0x7BA8 (112 entries x2) and position-id map at 0x7C88 (8 B/col, value = row*21+col, 0x14 = none). With 21
  columns the old tables would be read past their end (garbage col/row -> garbage LED-effect state). I relocated both
  to free flash (0x6A40 and 0x6BA0, 168 entries, cols 14-20 = identity, value row*21+col) and repointed the two literal
  pool words 0x3774/0x3778 (only 0x3374 uses them; checked all references).
- Column state array (previous row bits per column): pool word at 0x3B88 -> RAM 0x20000298, exactly 14 bytes, next
  variable at 0x200002A6, so it cannot just grow. Relocated to 0x200013B0..0x200013C4 (21 B). That is the lowest part
  of the Keil stack area (heap=stack-limit=0x200013A0, SP top 0x200015A0, see reset data at 0x604C): memory I cannot
  prove is free, only unreferenced by any literal in the image. The array must start at zero, so a 24-byte trampoline at
  0x6A00 (free flash, nothing references 0x6944..0x6FFF) wraps the GPIO init call at 0x576, runs it, then zeroes the 21 bytes.
- Esc: HID map cells (col0,row1) = 0x29 and (col0,row0) = 0x29 (same value). Row bits are P3.11..P3.7 = rows 1..5; row 0
  is never read by 0x3AE6, so the F row / row 0 cannot type with this code (contradicts "F row works"; unexplained). Column 0 =
  P0.8. Neither the Esc column nor its row touches P1.9-12, and the earlier 2-byte patch only changes P1 DATA at read time,
  so statically the patch cannot break Esc. Unverified alternative: Esc is physically on a column in the 14..20 range (P1.6-12);
  then it never worked via a correct path (it only "worked" through the permanently high P1.9-11 columns), and v2's
  discovery cells will show it: look for which letter/digit Esc now types.
- Other places that still assume 14 columns and were NOT changed: 0x3374 effect loops (cmp #0xe at 0x3460/0x34CE/0x3622/
  0x375E) and the arrays they use (0x379C..0x37A8, 14 B each), and AF08 `cmp #0xe`. Effect: reactive-lighting residue on
  columns 14-20 only; no effect on typing.
- 0x1A86 (`cmp #0x11` second scan consumer, no caller found; dead code) set to 0x15 as requested.

## Discovery map (HID usage each scanned cell types). Rows 1..5 = bits 1..5; bits 0,6,7 are never read.
| col (pin) | row1 | row2 | row3 | row4 | row5 |
|---|---|---|---|---|---|
| 14 (P1.6) | a | b | c | d | e |
| 15 (P1.7) | f | g | h | i | j |
| 16 (P1.8) | k | l | m | n | o |
| 17 (P1.9) | p | q | r | s | t |
| 18 (P1.10) | u | v | w | x | y |
| 19 (P1.11) | z | 1 | 2 | 3 | 4 |
| 20 (P1.12) | 5 | 6 | 7 | 8 | 9 |
HID usages: a=0x04 .. z=0x1D (consecutive), 1..9 = 0x1E..0x26. Written at 0x674A + (col-14)*8 + row. No modifiers, no repeats,
no codes >= 0x80 (codes >= 0x80 are internal function keys; 0x9D/0x9E etc. switch lighting profiles, see below).
Physical rows are P3.11 (row1), P3.10, P3.9, P3.8, P3.7 (row5).

## Byte changes v2 vs patched-ek361w.bin (offset: old -> new) and confidence
| page(s) (64 B) | offsets | change | confidence |
|---|---|---|---|
| 21 | 0x576-0x579 | `bl 0x5B28` -> `bl 0x6A00` (trampoline) | high (decoded) |
| 106 | 0x1A86 | 0x11 -> 0x15 | high, dead code |
| 117 | 0x1D5C-0x1D5F | pool 0x20000298 -> 0x200013B0 (dead code user) | high |
| 221 | 0x3774-0x3777, 0x3778-0x377B | 0x7BA8->0x6A40, 0x7C88->0x6BA0 | high |
| 227 | 0x38D8 | 0x0E -> 0x15 (scan 21 columns) | high |
| 238 | 0x3B88-0x3B8B | 0x20000298 -> 0x200013B0 | high that it is read; medium that the RAM is free |
| 413 | 0x674A-0x677F | discovery HID cells | high (data) |
| 424 | 0x6A00-0x6A17 | trampoline + pool word | high |
| 425-430 | 0x6A40-0x6B8F | relocated index table (336 B) | high |
| 430-433 | 0x6BA0-0x6C47 | relocated position map (168 B) | high |
Pages to flash for v2 relative to what is on the board: 21, 106, 117, 221, 227, 238, 413, 424, 425, 426, 427, 428, 429,
430, 431, 432, 433 (17 pages). Only 21, 221, 227, 238, 413 and 424 are needed for typing; 106/117 are dead-code consistency;
425-433 are the relocated effect tables (without them 0x3374 reads past its tables and may mis-light only).
Overall confidence that columns 14-20 are scanned and typed as in the table: medium (unknown: whether the numpad lines are really
P1.6-12, and the rowbit-per-pin polarity matches). Risks: stack-bottom RAM; scan period per full sweep grows 14 -> 21 slots (+50%);
P1.9-12 are also the PWM sink lines of the LED scan (0x5660) and are forced low before each row read (already so in the earlier
patch): expect minor flicker of whatever LEDs hang on them; if Esc or other keys type letters from the new table, that key sits in
columns 14-20.

## (c) Caps/Num lock LEDs: VERIFIED NEGATIVE in this firmware
- USB class handler: SET_REPORT with wValueH=2 (output report) arms the data stage (0x3C8E sets bit 9 of [0x20000350]
  at +0x54 of struct 0x200002F8), then 0x185C..0x188C reads the received word and stores byte 0 into RAM 0x200002F8
  (bits 0..2 = Num/Caps/Scroll as in HID). The only reader of that byte is the GET_REPORT echo (0x3E0C). No code reads it to
  drive a GPIO or the LED effect. So this firmware has no host-lock indicator at all (nothing to re-pin; code would have to be added).
- Pins: the only multiplexed LED matrix found is P3.4/P3.5/P3.6 (3 common lines, state machine 0x5660) x P1.9..P1.12
  (4 sink lines with 3-step PWM compare against counter 0x2000025A), i.e. 12 LED slots. A 4-LED top-right group matches P1.9-12
  numerically, but that is a guess; which common line is the indicator row is not determinable statically. These same P1.9-12 are
  the likely numpad columns, so they are probably shared.
- Not done: adding a handler. A candidate hook is the stored byte [0x200002F8] tested bit0/bit1 inside the ISR (0x5988) driving
  P3 BSET/BCLR; I did not write it because the pin is unknown and a wrong pin could short a matrix line.

## (d) Lighting mode changes every 2-3 s: NOT RESOLVED
- Saved state page is flash 0x7000 (page 448), written by 0xE2A6 (marker A5 then RAM [0x1E6],[0x1F7],[0x215],[0x20F],[0x211],
  [0x219],[0x21A],[0x21B],[0x1DC],[0x1E5],[0x14E] ...) and loaded at startup (0x2520, 0x26A0 ... read 0x7004/0x7005). Current
  content in all donors: `A5 0A 08 00 05 03 04 04 04 00 01 01`. Which byte is "effect id" is not proven.
- I found NO timer in the code that advances the effect/profile; changes are made by key codes (0x9D cycles profile 0..2 at
  0x30F0-0x3112, 0x9E toggles, 0xD0/0xDA/0x9C etc. in the handler at 0x2318-0x2F52, all through HID usages >= 0x80).
  No such usage exists in the visible keymap (only 0xA0-0xA7 modifiers and 0xAF), so a mapped cell cannot trigger it unless 0xAF
  (Fn, (col13,row5)) combined with a ghost row. The animation tick at 0xE304 only steps frames.
- Therefore I cannot propose config bytes with any confidence. Experiments that do not need guessing: (1) re-flash only page 448
  (0x7000) from donor-ek3104/gm108? NO, those pages are code in those images; do not. (2) Watch whether the flicker stops when
  P1.9-12 are not forced low (i.e. test the earlier patch vs. donor-ek361w) since that patch is the only one touching the LED sink
  lines; I consider the interaction with the P1.9-12 PWM the most plausible cause but it is a hypothesis.

## v4 (row 0 read) - patched-ek361w-v4.bin / v4b

Base: patched-ek361w-v3.bin. Hook: the final `mov r0,r4; pop {r4,pc}` of the row read at 0x3B54 becomes `bl 0x6C50`.
Trampoline at 0x6C50 (free flash): reads a GPIO DATA word, shifts the pin to bit 31, ORs it into r4 as row bit 0 (active high), then `mov r0,r4; pop {r4,pc}` (does not push; the real return address is already on the stack).
- v4  = P2.15 (DATA 0x40048000, bit 15). Evidence: in EK3104 the row read at ~0x28B8 uses P2.15 as bit 0 and P3.11..7 as bits 1-5, the same P3 order as EK361W (whose P3 rows are confirmed on the board). In EK361W P2.15 is already an input (P2 MODE 0x7FFE, CFG 0). Confidence: medium. Not verified on hardware.
  Also v4 sets HID 0x46/0x47/0x48 (PrtSc/ScrLk/Pause) at col 14/15/16 row 0 (GUESS: position taken from the standard layout, not verified).
- v4b = P3.12 (0x4004A000 bit 12), weak candidate (an input in the EK361W init). Only the pool constant and shift differ. Use only if v4 fails.
- Risk: if the pin floats or idles high, every F-row key is phantom-pressed. Reflash v3 to recover.
- Changed 64-byte pages vs v3: v4 = 237, 413, 433; v4b = 237, 433.
- Row-0 effect/position tables were not extended (lighting is wrong anyway).
- Columns 14-16 rows 1-5 still hold the discovery letters from v2 (only cols 17-20 were finalised in v3).

## Lock LEDs
Not solved. No code in EK361W consumes RAM 0x200002F8 except the GET_REPORT echo; EK3104 lock-LED driver not located (its GPIO calls go through helper functions 0x29E0/0x2A6E/0x2B72/0x2988 with port/pin as arguments, called in init sequence at 0x2C5C-0x2D22, so pins are only in immediate args, not decoded). No pin was guessed.

## Periodic lighting change
All callers of the flash save routine (0xE2A6/0x3FFE) are in the key handler (0x2318-0x2F52), 0x423E (host light-record command handler, copies the 16-byte record) and 0xDCFC. No firmware timer rewrites it. So the change is triggered by (a) phantom function-key presses, or (b) host commands. The host-side lighting app talks to this keyboard periodically: check that it is not sending light records. No freeze patch was built.

## v5 (LED port)
Not built. Porting needs the EK3104 LED index tables (0x8580/0x8630/0x8700..) plus drive code that also uses P2/P3 pins which EK361W uses as scan rows (P3.7-11), so the scan and LED drive may conflict. Not enough evidence for a safe image.

## v4c - patched-ek361w-v4c.bin (fail-closed row 0)
Base v3. Differences: pages 237 (hook at 0x3B54), 424 (0x6A0A: init zeroing 21 -> 32 bytes so the new state at RAM 0x200013C8 starts at 0), 433-434 (routine at 0x6C50, 104 bytes). Fn/function codes untouched.
Findings: EK3104 sets P2.15 up exactly like EK361W (MODE bit 15 = 0, CFG = 0 for all ports), so nothing to copy. The EK361W/EK3104 CFG encoding is not documented in the image (only P3.7 gets CFG 0x8000 = bits 15:14 = 0b10 in EK361W). The pull register is at +0x08, but I cannot verify that 0b10 means pull-down on SN32F240B (the datasheet is not available), so the routine does not trust it.
Routine: (1) first call sets P2 CFG bits 31:30 = 0b10 (same bits as the working row P3.7); (2) it samples P2.15 on the first 21 calls (one per column, returns row 0 = 0 meanwhile); (3) if the pin read 1 in more than 2 of 21 columns it is judged stuck-high/floating and row 0 is disabled forever (v3 behaviour); otherwise row 0 is read active high. Idle-low pin: F-row and Esc work. Idle-high pin: behaves exactly like v3 (no flood).
Note: with EK361W's scheme (selected column driven high, others low) a row pin with an external pull-up cannot detect keys at all, so if v4c leaves row 0 dead, P2.15 is probably not row 0 or row 0 needs the EK3104 scheme (column low).

## Indicator LEDs: EK3104 decode and v6 (NOT built: pin conflict)
EK3104 (verified in the disassembly): the SET_REPORT OUT stage (0x1ABC..0x1AE0, same code as EK361W 0x185C) stores the host byte at RAM 0x200007D4. The routine at 0x4744 reads it: bit0 -> P1.13, bit1 -> P1.14, bit2 -> P1.15, all via helper 0x2988 when the bit is set (that helper writes the port's +0x28 register = BCLR, i.e. pin LOW) and via 0x2D28 (BSET, pin HIGH) when clear. So polarity = ACTIVE LOW (bit set -> pin low = LED on); medium confidence on this polarity, as it rests on +0x28 being BCLR. The 4th LED is P1.12, tied to bit 7 of the byte at RAM 0x20000000 (unidentified flag, maybe Win-lock). Pins are set to output by 0x4824 via helper 0x29E0 (P1 pins 12-15). A periodic routine 0x47BE blinks all four (lamp test).
Conflicts in EK361W (verified):
- P1.12 = scan column 20 (numpad column) and an LED sink: unusable.
- P1.13, P1.14, P1.15 are driven by EK361W's own RGB matrix driver: 0x55F8 clears P1 DATA bits 15:13 at the start of every timer ISR (0x598A), and the driver (e.g. 0x5064, P1 BSET bit 15) sets them per LED.
So a hook writing these pins would fight the matrix driver (flicker/dim indicators and disturb lights), and P1.12 would break the numpad. v6 was not built. A clean fix needs the driver to leave P1.13-15 alone (patch 0x55F8 mask and the driver's BSETs), which is the v5 LED port and has not been analysed.

## v6 - patched-ek361w-v6.bin (v4c + indicators on P1.13/14/15, RGB driver released from those pins)
Differing pages vs v4c: 321 (0x5068), 323 (0x50CE/0x50E4), 334 (0x53A0), 338 (0x5484/0x54BC), 343 (0x55FC), 358 (hook call at 0x598A), 435 (new hook at 0x6CC0, 48 bytes).
RGB matrix (verified in the disassembly): 6 LED rows x 21 columns; each row has 3 "colour" lines selected by the switch at 0x4FDC (arrays R 0x2000095E, G 0x20000A5A, B 0x20000B56, 42 bytes per row).
 R rows0-5: P2.1, P2.5, P2.8, P2.11, P2.14, P1.15   G rows0-5: P2.0, P2.4, P2.7, P2.10, P1.13, P1.14   B rows0-5: P2.3, P2.6, P2.9, P2.12, P2.13, P3.3
Lines on P1.13/14/15 = G of row 4, G of row 5, R of row 5. Those are what v6 removes: row-4 green and row-5 (bottom row) red and green, so the bottom row only has blue and row 4 lacks green. Done by: 0x55FC mask 7->0 (stops the per-tick clear of P1.15:13); `movs r2,#1` -> `#0` at the 6 set sites (2 driver functions x 3 pins), making those sets no-ops.
Hook 0x6CC0 (called in place of `bl 0x55F8` at 0x598A, so every timer tick): calls 0x55F8, sets P1 MODE bits 15:13 = output, then P1 DATA = (DATA | 0xE000) & ~((byte[0x200002F8] & 7) << 13): bit0 Num -> P1.13, bit1 Caps -> P1.14, bit2 Scroll -> P1.15, low = on (as EK3104; polarity medium confidence). P1.12 untouched. No scan pin is used (columns P0.8-15/P1.0-12, rows P3.7-11/P2.15) and none of the 3-state LED pins (P3.4-6, P1.9-12).
Not done / remaining: the other 15 RGB lines are unchanged, and EK3104's RGB driver uses a different pin structure (helper-based, P1.6-11 / P2 low bits / P0.0-5 shared with its columns; not decoded), so the real wiring of the 15 remaining lines and of the removed row-4/5 colours is unknown. Wrong/random key lights therefore probably remain. EK3104's key->LED table could not be ported: it is not plain data usable by EK361W's driver (different row/line structure and indexing, tied to EK3104 code), so I did not touch 0x6A40/0x6BA0.

## v6b / v6c and recheck of the indicator path (static only, nothing flashed)

Images in `sfc-extra/`, built by `re/build6.py` (source of the v6c hook: `t6c.s` next to it). All 65536 B.
- **v6b** = v6 with opposite polarity (bit set -> pin HIGH, idle -> pins LOW). Two halfwords at 0x6CDE: `orrs r1,r3`(0x4319)->`bics r1,r3`(0x4399), `bics r1,r0`(0x4381)->`orrs r1,r0`(0x4301). Differs from v6 in page 435 only. Confidence the change is what it says: certain. Confidence it is the right polarity: LOW (see below, evidence favours v6).
  Diagnostic value: with v6b the idle state drives P1.13-15 low. If the LEDs are active-low (v6 polarity) all three come ON at boot and go off when a lock is set; that would prove pins and mode work and that the host byte is the missing piece.
- **v6c** = v6 (active low) plus a USB-independent self-test: the hook keeps a free-running 32-bit counter at RAM 0x200013D0 (stack-bottom RAM, next free address after the v4c state 0x200013C8..CA and the 32-byte zeroing; garbage start is fine) and lights one indicator at a time, `(cnt>>11)&3` = 0,1,2 -> Num, Caps, Scroll, 3 -> none; OR-ed with the host bits. Tick is a 16-bit timer, prescaler 0x17, MR 0xFF: about 0.13-0.5 ms depending on the clock, so one step lasts ~1-4 s. Differs from v6 in pages 435 and 436 (hook grew from 48 to 76 bytes). Confidence: code certain (disassembled; BL at 0x6CC2 -> 0x55F8 byte-identical to v6); usefulness: a diagnostic image, not a final one. If one LED chases: pins/mode/polarity are right and the host byte is the problem. If all three are lit except one at a time: polarity is inverted, use v6b. If nothing ever lights: the pins are not the indicators on this board (or LED supply), not a firmware-side bug.

### Recheck results (disassembly of v6)
1. Hook executes every tick: the timer vector (0x80) -> 0x5BAF -> `bl 0x5988` (only caller); 0x5988 = `push {r4,lr}; bl 0x6CC0(hook); bl 0x5BC6; ...; scan every 10th tick`. Hook = `push {lr}; bl 0x55F8; ...; pop {pc}`: returns to 0x598E, r4 untouched, r0-r3 were already clobbered by 0x55F8 in the original. Since keys type, the ISR and the hook return path are proven in practice too (a bad return would kill scanning).
2. Output mode: stock init 0x5B28 writes P1 DATA=0x0FFF, CFG=0, MODE=0xFFFF (all 16 P1 pins outputs, P2 MODE 0x7FFE, P3 MODE 0x78, so 1 = output). EK3104 helper 0x29E0 also writes MODE bit = 1 for P1.12-15 (called with r2=1) before driving them. 0x38FE only clears P1 MODE bits 0-8 (0x3AC0 sets bits 0-8 back), nothing clears bits 13-15. The hook's MODE write is therefore redundant but harmless.
3. Nothing else touches P1.13-15 after the hook: all references to the P1 base (0x40046000) were enumerated (pool words 0x5B0, 0xD14, 0x1008, 0x3BC4, 0x53C8, 0x57D8, 0x59E8, 0x5B74; no other pool word in 0x40044000-0x4004C000 apart from 0x40048008 and 0x400420A5). The idle routine 0x3AAE does `lsrs #13; lsls #13` = clears bits 0-12 only. 0x3B66 ORs 0x1FF. The 6 RGB set sites now shift 0 (no-ops: read +0x24, write the same value back). 0x55F8 clear mask is 0. Only non-per-tick users are the suspend/wake sequences at 0x24A and 0xC7E (stock; write P1 +0x24 and P0/P1/P2 +0x28; not reached in normal operation).
4. EK3104 polarity (re-verified): 0x2988 = read-OR-write +0x28 (BCLR, low) when the bit is set, 0x2D28 = +0x24 (BSET, high) when clear; and EK3104's wake sequence at 0xEFE-0xF1A drives P1.13/14/15/12 HIGH (= extinguish). So active-low is consistent in two places (confidence now medium-high, not just medium; the remaining assumption is only that +0x24/+0x28 are BSET/BCLR on SN32F240B, which the column scan of EK361W also relies on). Also: EK3104's driver 0x4824 returns early until a counter [0x4890] >= 10 and, when bit 16 of the word at its 0x4888 pool is set, runs a lamp-test blink instead of showing the lock byte; EK361W has no such gate (not needed).
5. Host path reaches the byte (EK361W): SET_REPORT = bRequest 9 -> switch table at 0x3EC6 -> 0x3CB6, which requires bmRequestType 0x21, wIndex = 0 (interface 0) and wValueH = 2 (output report) -> 0x3C8E arms bit 9 of [0x200002F8+0x54]; the data stage 0x185C (bit 9 set) reads the EP0 FIFO and `strb` byte 0 to 0x200002F8 with NO check of report id (wValueL) or length. The byte is also written by a vendor command at 0x4B5E (`cmd 0xB1`, byte = payload[2] & 7); nothing in the host app sources sends 0xB1. Nothing clears the byte.
6. HID descriptors: EK361W interface 0 (report descriptor at 0x642A, length 0x59 as in the config descriptor, boot keyboard, one IN endpoint 0x81) DOES contain the LED output report at 0x644A: `05 08 19 01 29 05 91 02 95 01 75 03 91 01` = 5 LED bits (Num, Caps, Scroll, Compose, Kana) + 3 padding, no report id, on the keyboard interface. EK3104 has the same bytes at 0x8036. No descriptor patch is needed. Interface 1 (descriptor 0x64BE, protocol field 2) is the NKRO/consumer/mouse one and has no LED output.
Conclusion: statically I could not find a firmware-side reason for dark LEDs (hook, mode, pins, host path all check out), so no fix beyond v6b/v6c was built. Ranked suspects left: (a) pins/wiring differ between EK3104's board and this board (v6c tells), (b) polarity (v6b tells), (c) macOS not sending the output report (e.g. Num Lock on macOS never sends a state; only Caps Lock does).
