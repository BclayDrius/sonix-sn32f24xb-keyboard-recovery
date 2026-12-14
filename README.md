# Reviving a bricked SONiX SN32F24xB keyboard (VSG Alnilam VG-KM983 case study)

**EN, short version.** A keyboard with a SONiX SN32F24XB MCU (USB `0c45:8006`) stopped responding after a host-side probe sent
unknown vendor commands (`04 xx` feature reports). No firmware backup existed. This repo documents how the chip was
brought back to life **without a programmer and without soldering**: entering the mask-ROM ISP, writing flash page by
page while using the whole-flash checksum as the only oracle, flashing sibling firmwares, and then patching one of them
(Cortex-M0 Thumb) so the matrix scan matches the real PCB. It also records what failed. Everything is reverse-engineered
and unofficial; use at your own risk.

## Resumen (ES)

Un teclado mecánico con chip **SONiX SN32F24XB** (USB `0c45:8006`, PCB `130-95102-01 REV:01 2020/07/20`) dejó de responder
(sin teclas, sin ACK) después de que una sonda en el host mandó comandos OEM desconocidos. No había copia del firmware
original. Se recuperó sin programador:

1. **Entrar al ISP de la ROM**: cortocircuitar el pad `BOOT` a masa al conectar el USB. Aparece como `0c45:7040`. La ROM no se
   puede brickear.
2. **Escribir la flash por páginas de 64 bytes** con el protocolo ISP (CMD 5 programar, CMD 6 checksum, CMD 7 volver al modo usuario).
   El chip estaba en protección CS1 y no hay comando de lectura, así que el único "oráculo" es el checksum de toda la ROM: la
   diferencia tras escribir una página da la suma de 16 bits de lo que había antes.
3. **Grabar firmwares hermanos** de la misma familia (E-Dra EK361W, EK308, EK3104, GM108, RK918) para ver cuál hace funcionar la placa.
4. **Parchear el EK361W** (analizado con desensamblado Thumb) para escanear las columnas y filas que usa la PCB real.
5. Una vez con un firmware hermano cargado, **se vuelve a entrar al ISP sin tocar la placa**: el comando de reinicio "HFD" de
   SonixFlasherC (`sonixflasher -v 0c45/8006 -r hfd`) funciona desde el firmware.

## Qué quedó funcionando y qué no

| Imagen | Resultado en la placa |
|---|---|
| RK918 | Luces bien, ninguna tecla |
| EK308 | Teclas fantasma (avalancha) |
| GM108 | Escribe, pero avalancha al pulsar |
| EK3104 (104 teclas) | Todas las luces bien, ninguna tecla |
| **EK361W + parches v3** | Letras, números y teclado numérico |
| **v4c** | + `Esc` y fila F1..F12 (lectura de la fila 0 por P2.15, con protección: se desactiva sola si el pin lee mal) |
| v4 (P2.15 activo alto, sin protección) | **Avalancha de teclas**: descartado |
| v6 | Indicadores Num/Caps en P1.13-15 (probado: **no encienden**, investigación abierta) |

Pendiente: indicadores de bloqueo, mapa de luces por tecla (el driver RGB del EK361W usa otro cableado), y el cambio
espontáneo de perfil de luces.

## Hallazgos de hardware (esta PCB)

- Columnas del teclado: `P0.8-15` y `P1.0-12` (21), activas en alto. Filas: `P3.11..P3.7` (filas 1-5) y **fila 0 = `P2.15`**.
- Teclado numérico = columnas 17-20 (`P1.9-P1.12`). El EK361W solo escanea 14 columnas: el parche sube el límite a 21 y rellena la tabla.
- Los 4 LED indicadores cuelgan de `P1.12-P1.15` (`P1.12` además es la columna 20 del numérico).
- El EK361W direcciona la matriz RGB con 6 filas × 21 columnas con 3 líneas de color por fila. Tres de esas líneas están en `P1.13-15`.

## Lecciones (lo importante si vas a tocar un teclado así)

1. **Haz una copia de la flash antes de tocar nada.** Sin copia, el firmware original no se puede recuperar. Con CS1 solo SWD
   (ST-Link + sonix_dumper) puede volcarla.
2. **No mandes comandos OEM desconocidos** (`04 xx`) a un teclado que funciona para "ver qué hace".
3. **Nunca envíes CMD 3 (cambiar nivel de seguridad) ni CMD 4 (borrado)**: CS1→CS0 borra todo el chip.
4. El checksum final puede quedar +1 por la prueba de idempotencia de la herramienta, y **una alarma de "borrado total" puede ser una
   coincidencia numérica** (el valor esperado coincidió con "página + resto 0xFF"). Comprueba el valor esperado antes de dar por
   perdida la flash.
5. Mientras corre el firmware este reescribe su propia flash (estado de luces), así que el checksum cambia entre lecturas: lee
   y escribe de inmediato, con reintento.
6. Grabar con un firmware equivocado puede mandar **teclas fantasma** a tu equipo: bloquea la pantalla antes.

## Contenido

- `docs/vendor-driver-protocol.md`: protocolo OEM (feature reports de 64 bytes) recuperado del driver de Windows por análisis estático.
- `docs/patch-notes.md`: análisis del firmware EK361W (rutina de escaneo, tablas, parches v2-v6) con direcciones y niveles de confianza.
- `patches/ek361w-patches.json`: **diferencias de bytes** de v3, v4c y v6 respecto a la imagen original del EK361W (con su SHA-256).
  No se incluyen imágenes de firmware de terceros: obtén la tuya del fabricante y verifica el hash.
- `tools/pagescan.c`: herramienta de grabación página a página (solo envía CMD 1, 5 y 6). Se compila junto a
  [SonixFlasherC](https://github.com/SonixQMK/SonixFlasherC) (GPL-3.0); copia el archivo a su `src/` y adapta el Makefile.
  Rechaza escrituras si el checksum no coincide con el esperado y se detiene ante una firma de borrado total.
- `tools/*.py`: scripts de desensamblado y de construcción de los parches.
- `logs/`: ejemplo de una escritura de una sola página y la respuesta ISP del chip.

## Procedimiento resumido

```bash
# 1) Entrar al ISP: puentear BOOT a GND y conectar (0c45:7040)  -- o, con un firmware hermano ya cargado:
sonixflasher -v 0c45/8006 -r hfd -i
# 2) Informacion del chip y checksum actual
./pagescan info
# 3) Escribir un rango de paginas (reintenta leyendo antes el checksum; el firmware lo cambia mientras corre)
./pagescan --yes --allow-cs-nonzero --allow-other-range --expect-checksum 0xXXXX write-file imagen.bin 235 236
# 4) Arrancar el firmware (sin escribir nada)
./pagescan user-mode
```

## Estado y cómo ayudar

Es un trabajo en curso. Ayuda especialmente: (a) el cableado real de los indicadores y de la matriz RGB de esta PCB,
(b) un volcado de la flash de otra unidad del mismo modelo por SWD, (c) imágenes SONiX equivalentes con mapa de matriz conocido.

Aviso: todo esto es ingeniería inversa sin soporte del fabricante. Puedes dejar tu teclado inutilizable.
El análisis y gran parte del código se hicieron con ayuda de Claude (Anthropic). Licencia: GPL-3.0 (ver `LICENSE`).
