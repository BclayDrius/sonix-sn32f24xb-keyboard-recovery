# SONiX SN32F24XB bricked keyboard recovery (0c45:8006 / 0c45:7040), no backup, no SWD

[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

How a **SONiX SN32F24XB keyboard that stopped responding after a firmware or "vendor command" accident** was brought back to life
**without a firmware backup, without SWD and without soldering**, using only the chip's mask-ROM ISP (`0c45:7040`), a `BOOT` pad
short, a page-by-page flasher and sibling firmwares. Case study: **VSG Alnilam VG-KM983** (E-Dra EK361W / EK3104 family,
PCB `130-95102-01`).

English first, [Español más abajo](#español). Docs: [Guide](docs/GUIDE.md) · [Post-mortem](docs/POSTMORTEM.md) ·
[Prompts for your AI agent](docs/AI-PROMPTS.md) · [Lighting protocol](docs/DASHBOARD-INTEGRATION.md) · [llms.txt](llms.txt)

---

## English

### Symptoms (what people search for)

- "keyboard not responding after firmware update / after flashing"
- "SONiX keyboard bricked", "SN32F248B bricked", "SN32F240B dead keyboard", "keyboard no keys no lights after sending HID command"
- "restore firmware without backup", "original firmware erased", "stock firmware lost SONiX"
- The keyboard enumerates as **`0c45:8006`** but types nothing, ignores lighting commands, or never ACKs feature reports.
- The keyboard shows up as **`0c45:7040`** ("SONiX USB MCU ISP" / bootloader) and never leaves it.
- Vendor software says "device not found" or "write failed"; Caps Lock does nothing.
- You (or your AI coding agent) sent unknown vendor feature reports (`04 xx`, bulk writes, "probe" scripts) to learn a protocol, and the keyboard died.

### Does this apply to me? (checklist)

- [ ] USB ID is `0c45:8006` in normal mode, or `0c45:7040` in ROM bootloader (`ioreg -p IOUSB -l`, `system_profiler SPUSBDataType`, `lsusb`).
- [ ] MCU is a SONiX **SN32F24xB** (SN32F248B / SN32F240B class). Read the chip marking (use a magnifier) or the PCB print.
- [ ] 64 KB flash, ISP info reports chip `SN32F24XB` and security level **CS1** (`pagescan info`).
- [ ] The board has an accessible **BOOT** pad (or a documented key combo) to force the ROM bootloader.
- [ ] You have **no** firmware dump of your own unit. (If you do, just write it back.)

If most boxes are ticked, this repo is for you. If your MCU is a SONiX SN32F29x, a Sinowealth, a Holtek or a Nuvoton part, the *ideas* carry over but the tools do not.

### TL;DR recovery path

1. **Stop sending anything to the keyboard.** Close every app that talks to it (vendor tool, dashboards, your own scripts).
2. **Enter the ROM ISP:** short the `BOOT` pad to GND while plugging in USB. It shows up as **`0c45:7040`**. The ROM cannot be bricked by a bad user flash.
3. **Read-only first:** `pagescan info` (CMD 1 and CMD 6 only). Note the chip, the CS level and the whole-ROM checksum.
4. **Flash a sibling firmware** from the same chip family, page by page, with `pagescan write-file` (CMD 5 only), using the whole-ROM checksum as the oracle because the ISP has **no read command**.
5. **Return to user mode** (`pagescan user-mode`, CMD 7) and test typing with the screen locked (a wrong firmware can type ghost keys).
6. Iterate: the matrix scan of a sibling firmware rarely matches your PCB. Patch it (Cortex-M0 Thumb) or build a SonixQMK port. Full steps in the [Guide](docs/GUIDE.md).
7. **Never send CMD 3 (set security level) or CMD 4 (erase).** Lowering CS1 to CS0 mass-erases the chip.
8. Once a working firmware is loaded, re-entering the ISP no longer needs a short: `sonixflasher -v 0c45/8006 -r hfd -i`.

### What works (status)

| Item | Status |
|---|---|
| Enter ROM ISP (`0c45:7040`) by `BOOT` short | Works, repeatable |
| Page-by-page write with checksum oracle (`tools/pagescan.c`) | Works |
| Re-enter ISP from a running sibling firmware (`sonixflasher -r hfd`) | Works (hangs the experimental QMK build, see below) |
| Sibling images tried: RK918, EK3104, EK308, GM108, EK361W | RK918 and EK3104: lights ok, no keys. EK308: ghost keys. GM108: types, then key avalanche. EK361W: best base |
| EK361W + patches v3 | Letters, digits and numpad type |
| v4c (fail-closed row 0 read on P2.15) | Adds `Esc` and F1..F12 |
| v4 (P2.15 unguarded, active high) | Rejected: key avalanche |
| v6 (indicators on P1.13-15) | Built and flashed; Num/Caps LEDs do **not** light (open) |
| Per-key lighting map for this PCB | Open (EK361W RGB driver uses different wiring, see [rgb-wiring](docs/rgb-wiring.md)) |
| Spontaneous lighting profile change | Open (no firmware timer found; see [patch notes](docs/patch-notes.md)) |
| SonixQMK port (`qmk/alnilam/`) | Builds and boots; keys and lights **unverified**; its ISP-reset hung it (fix prepared, not confirmed) |
| Original firmware | **Not recoverable** (no dump existed, CS1 blocks reading over USB) |

### Repository map

| Path | Content |
|---|---|
| [docs/GUIDE.md](docs/GUIDE.md) | General step-by-step guide, tools, checksum oracle, glossary, FAQ, legal |
| [docs/POSTMORTEM.md](docs/POSTMORTEM.md) | Blameless-but-direct account of how an AI assistant bricked the keyboard |
| [docs/AI-PROMPTS.md](docs/AI-PROMPTS.md) | Safe-session rules and copy-paste prompts for AI coding agents; stable summary for agents |
| [docs/DASHBOARD-INTEGRATION.md](docs/DASHBOARD-INTEGRATION.md) | Vendor lighting protocol (`04 18`, `04 13`, `04 02`, `04 F0`) for host apps |
| [docs/vendor-driver-protocol.md](docs/vendor-driver-protocol.md) | OEM protocol recovered from the Windows driver (static analysis) |
| [docs/protocol-ajazz-oem.md](docs/protocol-ajazz-oem.md) | Same OEM family as seen in an AJAZZ driver, lighting packet confirmed on hardware |
| [docs/patch-notes.md](docs/patch-notes.md) | EK361W analysis and patches v2 to v6, with addresses and confidence |
| [docs/rgb-wiring.md](docs/rgb-wiring.md), [docs/siblings.md](docs/siblings.md), [docs/closest-boards.md](docs/closest-boards.md) | RGB wiring decode, sibling firmware survey, closest published boards |
| [tools/pagescan.c](tools/pagescan.c) | Careful page-by-page ISP tool (only CMD 1, 5, 6, 7) |
| [tools/](tools) | Disassembly / patch-building scripts |
| [patches/ek361w-patches.json](patches/ek361w-patches.json) | Byte diffs for v3, v4c, v6 with SHA-256 (no firmware images included) |
| [qmk/](qmk) | SonixQMK port attempt and RGB wiring files |
| [logs/](logs) | Example ISP logs |
| [llms.txt](llms.txt) | Machine-readable index for AI agents |

### Rules of the road

- Back up the flash **before** experimenting. With CS1 only SWD (ST-Link + `sonix_dumper`) can read it.
- Never send unknown vendor commands (`04 xx`) to a working keyboard "to see what it does".
- Never send CMD 3 or CMD 4 to the ISP.
- No third-party firmware images or vendor binaries are included here; fetch your own from the manufacturer or the
  [SonixQMK Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database) and verify hashes.

### Help wanted

Real pin wiring of the indicators and RGB matrix for PCB `130-95102-01`; an SWD dump from another unit of the same model; matrix-known
SONiX images; reports from other boards ([open an issue using the template](.github/ISSUE_TEMPLATE/report-your-board.yml)).
See [CONTRIBUTING.md](CONTRIBUTING.md).

Everything here is reverse-engineered and unofficial. You can brick your keyboard. Analysis and much of the code were produced with the help of
Claude (Anthropic), the same assistant that caused the incident described in the [post-mortem](docs/POSTMORTEM.md). License: GPL-3.0.

---

## Español

### Síntomas (lo que la gente busca)

- "teclado no responde después de actualizar el firmware", "teclado brickeado", "teclado SONiX muerto"
- "restaurar firmware sin copia de seguridad", "firmware original borrado"
- El teclado aparece como **`0c45:8006`** pero no escribe, no responde a las luces o no confirma los feature reports.
- Aparece como **`0c45:7040`** (bootloader / "SONiX USB MCU ISP") y no sale de ahí.
- Tú (o tu agente de IA) mandaste feature reports desconocidos (`04 xx`, escrituras en bloque, scripts de "sonda") para aprender el protocolo y el teclado dejó de funcionar.

### ¿Aplica a mi caso? (lista rápida)

- [ ] El ID USB es `0c45:8006` en modo normal o `0c45:7040` en el bootloader de ROM (`ioreg -p IOUSB -l`, `system_profiler SPUSBDataType`, `lsusb`).
- [ ] El MCU es un SONiX **SN32F24xB** (clase SN32F248B / SN32F240B): mira el marcado del chip o la serigrafía de la PCB.
- [ ] 64 KB de flash; `pagescan info` indica `SN32F24XB` y nivel de seguridad **CS1**.
- [ ] La placa tiene un pad **BOOT** accesible (o una combinación de teclas) para forzar el bootloader de ROM.
- [ ] **No** tienes un volcado del firmware de tu unidad. (Si lo tienes, simplemente escríbelo de vuelta.)

### Ruta de recuperación (TL;DR)

1. **Deja de mandarle cosas al teclado.** Cierra toda app que le hable (software del fabricante, dashboards, tus scripts).
2. **Entra al ISP de la ROM:** cortocircuita el pad `BOOT` a masa al conectar el USB. Aparece como **`0c45:7040`**. La ROM no se puede brickear con una flash de usuario mala.
3. **Primero solo lectura:** `pagescan info` (solo CMD 1 y CMD 6). Anota chip, nivel CS y el checksum de toda la ROM.
4. **Graba un firmware hermano** de la misma familia, página por página, con `pagescan write-file` (solo CMD 5), usando el checksum de toda la ROM como oráculo porque el ISP **no tiene comando de lectura**.
5. **Vuelve al modo usuario** (`pagescan user-mode`, CMD 7) y prueba con la pantalla bloqueada (un firmware equivocado puede escribir teclas fantasma).
6. Itera: el escaneo de matriz de un firmware hermano casi nunca coincide con tu PCB. Parchéalo (Cortex-M0 Thumb) o haz un port a SonixQMK. Pasos completos en la [Guía](docs/GUIDE.md).
7. **Nunca envíes CMD 3 (cambiar nivel de seguridad) ni CMD 4 (borrado).** Bajar de CS1 a CS0 borra todo el chip.
8. Con un firmware que funciona ya no hace falta puentear: `sonixflasher -v 0c45/8006 -r hfd -i` reentra al ISP.

### Qué funciona (estado)

| Elemento | Estado |
|---|---|
| Entrar al ISP de ROM (`0c45:7040`) puenteando `BOOT` | Funciona, repetible |
| Escritura por páginas con oráculo de checksum (`tools/pagescan.c`) | Funciona |
| Reentrar al ISP desde un firmware hermano (`sonixflasher -r hfd`) | Funciona (cuelga el build QMK experimental) |
| Imágenes hermanas probadas: RK918, EK3104, EK308, GM108, EK361W | RK918 y EK3104: luces bien, sin teclas. EK308: teclas fantasma. GM108: escribe y luego avalancha. EK361W: la mejor base |
| EK361W + parches v3 | Letras, números y teclado numérico |
| v4c (lectura de fila 0 con protección, P2.15) | Añade `Esc` y F1..F12 |
| v4 (P2.15 sin protección) | Descartado: avalancha de teclas |
| v6 (indicadores en P1.13-15) | Construido y grabado; los LED Num/Caps **no** encienden (abierto) |
| Mapa de luces por tecla de esta PCB | Abierto ([rgb-wiring](docs/rgb-wiring.md)) |
| Cambio espontáneo de perfil de luces | Abierto ([notas de parches](docs/patch-notes.md)) |
| Port SonixQMK (`qmk/alnilam/`) | Compila y arranca; teclas y luces **sin verificar**; el reinicio al ISP lo colgaba (arreglo preparado, sin confirmar) |
| Firmware original | **No recuperable** (no había copia; CS1 impide leer por USB) |

### Reglas

- Haz una copia de la flash **antes** de experimentar. Con CS1 solo SWD (ST-Link + `sonix_dumper`) puede leerla.
- Nunca mandes comandos OEM desconocidos (`04 xx`) a un teclado que funciona "para ver qué hace".
- Nunca envíes CMD 3 ni CMD 4 al ISP.
- No se incluyen imágenes de firmware de terceros ni binarios del fabricante.

### Documentación

[Guía general](docs/GUIDE.md) · [Post-mortem (en inglés)](docs/POSTMORTEM.md) · [Prompts para tu agente de IA](docs/AI-PROMPTS.md) ·
[Protocolo de luces para apps](docs/DASHBOARD-INTEGRATION.md) · [Cómo ayudar](CONTRIBUTING.md)

Todo es ingeniería inversa sin soporte del fabricante; puedes dejar tu teclado inutilizable. El análisis y gran parte del código se hicieron con ayuda de
Claude (Anthropic). Licencia: GPL-3.0.
