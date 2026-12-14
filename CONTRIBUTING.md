# Contributing

Thanks for helping. The most useful contributions are **reports from other boards** and **verified facts**.

## Report your board
Open an issue with the "Report your board" template: USB VID:PID in normal and ROM mode, PCB print, MCU marking, what you tried and what worked.
Include `pagescan info` output (chip, CS level, checksum). Remove serial numbers and any personal identifiers from logs before posting.

## Rules
- **No firmware binaries, vendor installers or copyrighted vendor assets.** Share SHA-256 hashes, source links and byte-diff patches instead.
- **No hardware probes in the name of research.** Do not contribute scripts that send unknown vendor commands to working keyboards. Protocol findings must come
  from static analysis or from a unit you have already backed up with SWD.
- Mark every claim as **verified** (with how: disassembly address, log, observation on hardware) or **hypothesis**. Do not invent numbers.
- Never add tools or docs that send ISP CMD 3 or CMD 4, except to warn against them.
- Keep logs and code comments in their original language; documentation is English first, Spanish second where the README requires it.
- By contributing you agree your contribution is licensed GPL-3.0, like the rest of the repo.

## Wanted
Real pin wiring of indicators and the RGB matrix for PCB 130-95102-01; an SWD dump from another unit of the same model; matrix-known SONiX images; confirmation of the
QMK build's keys and lights; more sibling analysis.

## AI-assisted contributions
Welcome, but read [docs/AI-PROMPTS.md](docs/AI-PROMPTS.md) and [docs/POSTMORTEM.md](docs/POSTMORTEM.md) first, and state what was actually observed versus inferred.
