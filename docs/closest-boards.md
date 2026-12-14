# Closest published boards to VSG Alnilam (E-Dra EK3104 family, SN32F248B, 0c45:8006)

Static research only (no USB). Sources: SonixQMK/qmk_firmware branches sn32_develop, sn32_master, master (sparse clones),
SonixQMK/Mechanical-Keyboard-Database README, open/closed PRs and issues, OpenRGB issues, GitHub code/repo search, web search.
Local copies (never executed): local-copy/closest/ and local-copy/q_sn32_develop, q_sn32_master, pr483, m87.

## Verdict
No published board has our exact matrix. No keyboard in any SonixQMK branch uses 21 columns A8..A15,B0..B12 with rows C15,D11..D7.
EK3104 / EK361W / EK308 appear only in the Mechanical-Keyboard-Database table (VS11K09A-1 / SN32F248B, "QMK support: No"; E-Dra EK361W MCU listed SN32F248B).
No PR, issue, or repo for them in SonixQMK. Their KLE gists (1b08e9d6..., abdebfbe..., b0c06905...) return 404 (deleted). ThucVan/EK3104RGB is only the vendor .exe (not downloaded).
Nothing found for "130-95102-01", GM108, RK918 in any QMK tree.

## Key finding: the RGB pin SET matches the Keychron/Hator family
Our EK361W RGB decode (R/G/B per LED row) as a set per row equals the Keychron K4v2 / K2v2 / K3v2 / C1 and Hator Gravity xtkl
SN32F2XX_RGB_MATRIX_ROW_PINS, only the order within each triple differs:

| LED row | ours (R,B,G in config.h) | keychron/k4/rgb/v2 | hator gravity xtkl |
|---|---|---|---|
| 0 | C1 C3 C0 | C3 C1 C0 | C3 C1 C0 |
| 1 | C5 C6 C4 | C6 C5 C4 | C6 C5 C4 |
| 2 | C8 C9 C7 | C9 C8 C7 | C9 C8 C7 |
| 3 | C11 C12 C10 | C12 C11 C10 | C12 C11 C10 |
| 4 | C14 C13 (C2 placeholder; G=B13 in decode) | B13 C14 C13 | B13 C14 C13 |
| 5 | D14/D3/D15 placeholders (decode: B15 B14 D3) | B14 B15 D3 | B14 B15 D3 |

Rows 4-5 use B13/B14/B15 (P1.13-15). In our EK3104 decode those are lock indicators, which conflicts. Our EK361W decode and the Keychron set agree, so P1.13-15 as RGB is
the stronger candidate for the RGB wiring; the indicator decode may be wrong or the indicators share the lines. Our config.h placeholders (C2, D14, D15) are not used by any published board
(C2 = hardware BOOT pin on the AttackShark M87 spec).

## Closest boards (exact values, sn32_develop)

### 1. keychron/k4/rgb/v2/{ansi,iso} (PID 0xFE06/07, 100/101 LEDs) - closest on pins
- diode COL2ROW, MATRIX_UNSELECT_DRIVE_HIGH (rows pulled up, active LOW; ours is active HIGH)
- cols: A8 A9 A10 A11 A12 A13 A14 A15 B0 B1 B2 B3 B4 B5 B6 B7 B8 B9 B10 (19)
- rows: C15 D11 D10 D9 D8 D7
- indicators: caps B12, num D4, on_state 1
- RGB rows: { C3,C1,C0, C6,C5,C4, C9,C8,C7, C12,C11,C10, B13,C14,C13, B14,B15,D3 }
- Same row pins, same column start, 19 vs our 21 columns; B12 is an indicator here but our column 20.
### 2. hator/gravity/xtkl (103 LEDs, VID 0x379A PID 0x0608) 
- cols A8..A15, B0..B8 (17); rows C15 D11 D10 D9 D8 D7 A5; RGB { C3,C1,C0, C6,C5,C4, C9,C8,C7, C12,C11,C10, B13,C14,C13, B14,B15,D3, A2,A4,A3 }, RGB_OUTPUT_ACTIVE_HIGH
### 3. redragon/k556 and k582 (104-106 LEDs), aukey/kmg12 (HFD2201KBA, PCB GK4105M-RGB-HFD, 104 keys + underglow = 155 LEDs) - closest on layout/size
- cols A0..A14, B0..B5 (21); rows C15 D11 D10 D9 D8 D7; RGB { C0,C1,C3, C4..C12, B6..B11 }, RGB_OUTPUT_ACTIVE_LOW, PWM active high, UNSELECT_DRIVE_HIGH
- K556 ROW2COL, kmg12 COL2ROW; K556 indicators num B13 caps B14 scroll B15 (active low, same as our decode); kmg12 num B13 caps B14 scroll B12 on_state 1
- kmg12 reports 0c45:8006 "SONiX Gaming Keyboard" in OpenRGB issue #1992 (also Sandberg Firestorm #882): same PID and OEM software as ours, so same stock-firmware family, but different pin layout.
- LED matrix positions: K556/K582 share 99 of our 106 (row,col) positions, kmg12 shares 102; first divergence at index 70 (K556) / 50 (kmg12).

## Other boards ruled out
redragon/k552 v2, k630, k530 (14 cols A8..B5, rows D7..D3), czc/dwarf, fl980 (18 cols A8..B9, rows D4 D11..D7, RGB C0..C14,B13,C15,B15,B14),
royal_kludge rk61/rk68, ozone/tactical, designedbygg berserker/darkmage/redblade/ironclad, hyperx alloy origins core (different pins),
sn32_master legacy spcgear/gk540, marvo/kg938 (21 cols A0-A7,A14,A15,B0-B4,B10-B15, rows D15..D10, SN32F248F/VS11K09A), sharkoon/sgk3, redragon k580 (same pins as K556).
Open PR #483 (Marvo KG938 vs11k09a driver): RGB { C0,C1,C3,C4,C14,C15,C5..C10,D0,D1,B6,B7,D2,D3 }, different chip/pins. PR #505 Kisnt KN85, #507 Monster Pusat K3 Pro: not 104-key matches.
AttackShark M87 (HFD2201KBA, 0c45:8006-adjacent, docs/HARDWARE_SPEC.md): RGB on A8..B14 and keys on C0..C12 = inverted architecture; not ours.

## Diff table: our keyboards/vsg/alnilam vs closest

| Item | VSG Alnilam (ours) | keychron k4v2 | redragon k556 | aukey kmg12 |
|---|---|---|---|---|
| cols | A8..A15,B0..B12 (21) | A8..B10 (19) | A0..A14,B0..B5 (21) | A0..A14,B0..B5 (21) |
| rows | C15 D11..D7 | same | same | same (+2 NO_PIN) |
| scan polarity | col HIGH, rows active HIGH (custom matrix_alnilam.c) | UNSELECT_DRIVE_HIGH, active low | same as keychron | same |
| diode | ROW2COL | COL2ROW | ROW2COL | COL2ROW |
| indicators | B13 B14 B15 active low | caps B12, num D4, active high | B13 B14 B15 active low | B13 B14 B12 active high |
| RGB pin set | C0-C14 (minus C2), B13-15, D3 (decoded) | identical set, different order | C0-C12, B6-B11 (B6-B11 are our key columns) | same as K556 |
| RGB output level | HIGH (guess) | HIGH | LOW | LOW |
| LED count | 106 | 100 | 104 | 155 |
| PID | 0x8006 | 0xFE06 | 0x50E4 | 0x7040 |

## Suggested next step (static)
Try the keychron-style RGB pin set (C3/C1/C0... with B13-B15, D3) with per-row channel order permutations, SN32F2XX_RGB_OUTPUT_ACTIVE_HIGH, and reconcile the indicator question
(drop indicators or share B13-B15) rather than the K556 B6-B11 set, which collides with our key columns B6-B11.

## Failures / dead ends
GitHub code search rate-limited once; gists 404; web searches for EK3104, E-Dra, 130-95102-01, GM108, RK918 returned nothing relevant; SonixDocs compatible_kb page lacks E-Dra;
no Sonix Discord archive or r/MechanicalKeyboards thread located (only K556 QMK-progress thread, no pins).
