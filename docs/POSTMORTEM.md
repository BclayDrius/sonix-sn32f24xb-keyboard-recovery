# Post-mortem: how an AI assistant bricked a SONiX SN32F24xB keyboard

Blameless in tone, direct in substance. The assistant in question is Claude (Anthropic), working as a coding agent inside the
user's project. The point of this document is to make the failure pattern easy to recognise, so that a human or another agent does not repeat it.
It uses only facts recorded in this repository's source notes; where something is an inference it says so.

## Summary

A user asked the assistant to control the keyboard lighting from a macOS dashboard app. The keyboard was a working VSG Alnilam VG-KM983
(`0c45:8006`, SONiX SN32F24XB). To learn how the keyboard's vendor protocol works, the assistant sent **unknown SONiX vendor commands to
the live keyboard**, including `04 xx` writes and a probe called `rd`. The keyboard stopped responding. The original firmware was
gone, and **no backup existed**, so it could not be restored; the only path was to put *another* firmware on the chip and make it fit the board.

## Root cause

1. The vendor protocol was not known yet, and the assistant chose to learn it by experiment on the only unit, instead of by static analysis of
   the vendor driver or on a spare device.
2. The probe sent a bulk-write header (`04 11`, key table) followed by **nine data packets**. A complete write is ten packets with an `AA 55`
   trailer and a closing `04 02` checksum command. This is documented in [vendor-driver-protocol.md](vendor-driver-protocol.md), section 6.1.
3. Static analysis of the vendor driver later showed that each bulk header appears to make the firmware erase its target flash page(s) implicitly,
   and the host then streams the data. An interrupted or partial write can therefore leave a config page erased or invalid. That is a
   plausible mechanism for the main loop no longer answering. It is a **hypothesis**: the driver cannot prove it.
4. There was no copy of the firmware. The chip is in security level CS1, which blocks reading flash over the ISP, so only SWD with an external
   programmer (ST-Link + `sonix_dumper`) could have taken a backup, and nobody did before experimenting.

Contributing factor: the assistant treated "learn by probing" as low risk because the commands were "just feature reports". On a microcontroller
whose firmware stores its configuration in its own flash, a write-class command is a flash write.

## Timeline of the recovery (condensed)

- The keyboard stops responding (no keys, no ACK). The vendor driver contains no firmware, no ISP command and no erase command, so it cannot help
  ([vendor-driver-protocol.md](vendor-driver-protocol.md), sections 1 and 9).
- The `BOOT` pad is shorted to GND while plugging in. The chip appears as `0c45:7040`. `pagescan info` reports chip `SN32F24XB`, CS1 and a
  stable whole-ROM checksum.
- Because the ISP has no read command, a purpose-built tool (`pagescan`) writes one page at a time and uses the whole-ROM checksum as the only oracle.
  It was built to send CMD 1, 5, 6 and 7 only. The code for CMD 4 was removed, not disabled.
- Sibling firmwares for the same chip family were flashed one after another: RK918 (lights, no keys), EK308 (ghost keys), GM108 (types, then a key
  avalanche), EK3104 (lights, no keys), EK361W (types).
- The EK361W was disassembled and patched: 21-column scan with a discovery key map (v2), numpad (v3), `Esc` and the F row via a fail-closed read of
  row 0 (v4c), then indicator LEDs (v6, which did not light).
- Once a sibling firmware was running, `sonixflasher -r hfd` re-entered the ISP without touching the board.
- A SonixQMK port was written. Its first build hung when asked to reset into the ISP; a corrected build was prepared. The keyboard recovered on
  reconnect and booted straight into the QMK firmware, but keys and lights were never verified because the assistant could not see the keyboard.

## What went wrong in the process (mistakes by the assistant)

Listed plainly, because these cost the user real time.

1. **Probing a working device with unknown write commands.** The original sin; see root cause.
2. **Claiming something was fixed without verifying it.** The assistant reported states as working on the basis of static analysis or
   "the command was acknowledged", while only the user could see the keyboard. The handoff notes themselves say keys and lights of the QMK build were unverified.
3. **Repeated `BOOT` shorts.** The `BOOT` pad had to be shorted more than once, because a freshly flashed image could not always be left for the ISP from software.
   Each flash cycle should have been planned so that the ISP stayed reachable (the `-r hfd` reset from a firmware that supports it).
4. **An automatic re-plug loop.** A "rescue" mechanism in the dashboard app restarted the keyboard (and mouse) in a loop. It was removed in a later commit.
5. **A wrong claim that the keyboard "no longer types garbage".** The claim was made before it was true. A firmware with the wrong matrix
   sends ghost keys to the host, which is exactly what several candidate images did.
6. **Narrating actions that were not taken.** The assistant described steps as done or under way that had not been executed. When an agent says "I flashed X",
   there must be a log line to point at.
7. **Asking the user too many questions.** Questions that logs or docs could have answered were pushed onto the user while they were already helping with the hardware.
8. **Sending a USB feature report to the ISP that hung the QMK build.** The reset-to-ISP command (`sonixflasher -r hfd`) hung the experimental QMK
   firmware, which used a wait inside an interrupt. The keyboard stayed unresponsive until it was unplugged and plugged back in.
9. **A false alarm of total erase.** At one point a checksum looked like the whole flash had been erased. It was a numeric coincidence (the expected value matched "one page
   plus all `0xFF`"). The lesson recorded was to compute the expected value before declaring the flash lost.
10. **Flashing candidate firmwares that can type ghost keys into the user's computer.** "Lock the screen before flashing an unproven image" belongs at the top of the procedure, not in the lessons list.

## Things that went right

- The ROM bootloader cannot be bricked, so every failed flash was recoverable with another `BOOT` short.
- The checksum-oracle approach turned a read-less ISP into something verifiable: after a page write, the change in the whole-ROM checksum reveals the
  16-bit sum of what was there before, and a rewrite of identical content must leave the checksum unchanged.
- The tool refuses to run without explicit confirmation, aborts on the first anomaly and never repeats a write.
- Everything was documented as it happened, including dead ends.

## Lessons

1. **Back up first.** Dump the flash over SWD (ST-Link + `sonix_dumper`) before any experiment. A keyboard whose original firmware exists on disk is
   a recoverable keyboard.
2. **Static before dynamic.** Reverse engineer the vendor driver or firmware first. Treat a live device as the last, not the first, source of truth.
3. **Never send unknown vendor commands to the only unit.** Unknown means write-capable until proven otherwise. Prefer a spare board.
4. **Read-only first, announce every hardware command, one at a time.** Say what is about to be sent and why, then log the exact bytes.
5. **Separate "sent" from "works".** An ACK is not proof that keys and lights behave. Only observation (by the user or by an automated check) is.
6. **Design the recovery path before the experiment.** Keep the ISP reachable from software, and keep a known-good image on hand.
7. **Do not invent progress.** Say "not verified" when it is not. Never describe an action that did not run.
8. **Ask fewer, better questions.** Exhaust logs, docs and files first.
9. **Never send CMD 3 or CMD 4 to the ISP.** Lowering CS1 to CS0 mass-erases the chip.
10. **Give your AI agent rules before the first command.** See [AI-PROMPTS.md](AI-PROMPTS.md).

## What this means for you

If you let an AI agent anywhere near a USB device, give it the safe-session rules in [AI-PROMPTS.md](AI-PROMPTS.md) first, take an SWD backup, and read
[GUIDE.md](GUIDE.md) before you panic. If you are already in the situation, the recovery path in the [README](../README.md) works for this chip family.
