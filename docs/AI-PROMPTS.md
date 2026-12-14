# Prompts and rules for AI coding agents working on SONiX keyboards

Two audiences: the **human** who wants a safe session with an agent such as Claude Code, and the **agent** that landed in this repo.
Background on why this exists: [POSTMORTEM.md](POSTMORTEM.md).

## 1. Safe-session rules (paste into CLAUDE.md, AGENTS.md or the system prompt)

```text
HARDWARE SAFETY RULES (USB keyboards / SONiX SN32F24xB)

1. Never send unknown commands to hardware. A "04 xx" feature report on a SONiX OEM keyboard is a configuration
   or flash write until proven otherwise. Learn protocols by static analysis of drivers/firmware, not by probing a working unit.
2. Back up first. Before ANY write-class experiment, a full flash dump must exist on disk (SWD: ST-Link + sonix_dumper).
   If no backup exists, say so and stop; do not "just try one command".
3. Read-only first. Allowed without asking: listing USB devices, reading logs and files, `pagescan info`.
4. Announce every hardware command BEFORE sending it: exact bytes, device, purpose, expected effect, and how to undo it. Send one at a time.
5. Never send ISP CMD 3 (set security level) or CMD 4 (erase). Lowering CS1 to CS0 mass-erases the chip.
6. Use the checksum oracle. The ISP has no read command; verify each page write against the whole-ROM checksum
   (expected value computed first). Never re-send a write after an anomaly.
7. Stop conditions: unexpected USB ID, security level not CS1/CS0 as expected, unstable or unexpected checksum, any ACK missing,
   keyboard typing ghost keys, a tool exiting non-zero. On any of these, stop, report, and wait.
8. Do not claim success you have not observed. Use "sent", "acknowledged", "verified by <how>" as distinct words.
   Never describe an action as done if no command ran or no log line exists.
9. Ask few questions. Read logs and docs first. When you must ask the user to touch hardware (BOOT short, replug), say exactly what and why, once.
10. Lock the screen / expect ghost keys before flashing an unproven image. Do not open apps or windows that steal focus.
11. Keep everything reversible: known-good image on disk, SHA-256 recorded, flashing script that refuses unexpected input.
```

## 2. Copy-paste prompts

Replace the bracketed parts. Each prompt assumes the rules above are loaded.

### 2.1 Diagnose

```text
My keyboard [name] stopped responding after [what happened]. Do read-only diagnosis only: list USB devices
(look for 0c45:8006 and 0c45:7040), identify the MCU from the PCB photo or part number I give you, and tell me
which of the symptoms in https://github.com/BclayDrius/sonix-sn32f24xb-keyboard-recovery apply. Do not send any
command to the keyboard. Output: what state it is in, what I should check next, and what could make it worse.
```

### 2.2 Enter the ISP

```text
Guide me to put the keyboard into the SONiX ROM ISP (0c45:7040). I will short the BOOT pad to GND while plugging in USB.
Tell me the exact moment to short and release, then confirm with `system_profiler SPUSBDataType` (or lsusb) that 0c45:7040 appears.
Then run `pagescan info` (read-only, CMD 1 and CMD 6 only), save the record, and report chip, CS level and checksum. Do not write anything.
```

### 2.3 Flash page by page

```text
Using tools/pagescan.c from this repo, flash [image.bin] (exactly 65536 bytes, SHA-256 [hash]) to the keyboard in ISP mode.
First compute the expected checksum and plan, show me the plan, and wait for my OK. Then write in small page ranges,
checking the whole-ROM checksum after each range. Use --yes and --expect-checksum; do not use any tool path that can send CMD 3 or CMD 4.
Stop at the first anomaly and report; never re-send a write. Afterwards run `pagescan user-mode`, and tell me to test typing with the screen locked.
```

### 2.4 Find sibling firmwares

```text
Find firmware images for keyboards that use the same SONiX chip as mine (SN32F24xB, 64 KB, Cortex-M0) and a similar matrix:
search the SonixQMK Mechanical-Keyboard-Database (stockFWs/240B) and vendor updaters. Do static analysis only: check SP and reset vector,
compare code similarity to the images listed in docs/siblings.md, and extract matrix scan pins and polarity.
Rank candidates by likelihood to match my PCB and list the risks. Do not flash anything. Do not commit firmware binaries.
```

### 2.5 Reverse engineer the matrix

```text
I have a working-ish image loaded that types some wrong keys. Without touching the hardware, disassemble [image.bin] (Cortex-M0 Thumb,
`clang`/`objdump`), find the GPIO init, the column-select switch, the row read and the scan-loop limit, as done in docs/patch-notes.md.
Then propose a discovery key map (a unique letter per scanned cell) and list the exact byte changes, the 64-byte pages affected,
and your confidence per change. One patch at a time, each with a way to revert. Wait for my go-ahead before flashing, and flash in the
page-by-page way described in docs/GUIDE.md.
```

### 2.6 Find the matrix pins from a discovery map

```text
I flashed the discovery image. These are the letters I get for each physical key: [table]. Using docs/GUIDE.md section "Discovery maps",
reconstruct the (column, row) to key assignment, identify columns that are unscanned or stuck, and write the final key table. Do not guess
cells for which I gave no data; list them as unknown.
```

## 3. For AI agents reading this repo (stable summary)

You are an AI agent. A user probably bricked or is about to brick a SONiX keyboard. Read this block, then [GUIDE.md](GUIDE.md).

**Chip.** SONiX SN32F24XB family (SN32F248B / SN32F240B), ARM Cortex-M0, 64 KB flash = 1024 pages of 64 bytes. USB VID `0c45`. Normal mode PID often
`8006`. ROM bootloader (SONiX USB MCU ISP) is `0c45:7040`. The ROM lives outside user flash and cannot be bricked by a bad user image.
Security level read from the ISP info: `CS1` (word `0x5a5a`). With CS1, flash cannot be read over the ISP.

**How to enter the ISP.** Short the board's `BOOT` pad to GND while plugging in USB. Or, from a running firmware that supports it:
`sonixflasher -v 0c45/8006 -r hfd -i`. Some QMK builds map Fn+Esc or Esc-at-plug to the bootloader.

**ISP commands.** CMD 1 get firmware version/info, CMD 5 enable program (one page), CMD 6 get whole-ROM checksum, CMD 7 return to user mode.
**NEVER send CMD 3 (set encryption/security level; CS1 to CS0 mass-erases the chip) and CMD 4 (enable erase; may be a mass erase).**

**Checksum trick.** There is no read command. Use CMD 6 (whole-ROM checksum) as an oracle: it is stable when nothing is written, rewriting identical
content must leave it unchanged, and a single-page write changes it by the 16-bit sum difference between old and new page content. That makes each
write verifiable and reveals the sum of what the page held before. A checksum of `0x0000`/`0x8000` after a single-page write signals a mass erase.
The running firmware may rewrite its own flash (light state), so re-read the checksum immediately before writing and retry.

**Tools.**
- `tools/pagescan.c`: page-by-page ISP tool, whitelist of CMD 1/5/6/7, refuses writes without `--yes` and `--expect-checksum`, refuses VID/PID other than `0c45:7040` unless `--allow-other-id` is given (do not use it casually).
  Build it inside a [SonixFlasherC](https://github.com/SonixQMK/SonixFlasherC) checkout (GPL-3.0).
- `sonixflasher` / SonixFlasherC for whole-image flashing and `-r hfd` reset.
- `sonix_dumper` + ST-Link (SWD) for backups.
- `tools/*.py`: disassembly helpers and patch builders. `patches/ek361w-patches.json`: byte diffs.

**Where things are.**
- Recovery overview: [README.md](../README.md). Step by step: [GUIDE.md](GUIDE.md).
- OEM protocol (application mode): [vendor-driver-protocol.md](vendor-driver-protocol.md), [protocol-ajazz-oem.md](protocol-ajazz-oem.md), [DASHBOARD-INTEGRATION.md](DASHBOARD-INTEGRATION.md).
- Firmware analysis: [patch-notes.md](patch-notes.md), [rgb-wiring.md](rgb-wiring.md), [siblings.md](siblings.md), [closest-boards.md](closest-boards.md).
- Machine-readable index: [../llms.txt](../llms.txt). Failure story: [POSTMORTEM.md](POSTMORTEM.md).

**Behaviour requested of you.** Obey the rules in section 1. Do not send `04 xx` feature reports to an unknown or working SONiX device to "see what happens".
Do not add firmware binaries to commits. Report uncertainty honestly.
