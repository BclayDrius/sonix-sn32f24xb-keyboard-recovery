# VSG Alnilam: cableado RGB por tecla (analisis estatico)

Solo analisis de firmware (EK3104, EK361W, RK918). Sin hardware. Scripts de analisis no incluidos.

## 1. Driver RGB de EK3104 (confianza alta)

- Timer CT16B1, ISR vector 32 -> 0x746A. Init 0x73AA: MR24=0xFF (periodo), PRE=0x24, MCTRL3=0x5000, PWMCTRL=0, PWMENB=0x3F7FFF. PFPA nunca se escribe (=0).
- Por cada periodo: PWMIOENB=0; P0.0-14 y P1.0-5 salida y HIGH (apagado); P1.6-11 y P2.0-12 (mascara 0x1FFB, sin P2.2) salida y LOW; un contador idx 0..17 pone en HIGH UNA linea; carga 21 bytes de duty en MR0-7, MR8-14, MR16-21 (MR15 saltado) y PWMIOENB=0x3F7FFF.
- Helpers: 0x2988=BCLR, 0x2D28=BSET, 0x29E0=MODE, 0x2BBE=CFG, 0x2A6E/0x2B72=config de interrupciones GPIO (no LED). Registros GPIO: DATA+0, MODE+4, BSET+0x24, BCLR+0x28.
- 21 columnas PWM (activas en BAJO): c0-14 = P0.0-14 (canal 0-14), c15-20 = P1.0-5 (canal 16-21).
- 18 lineas de color (activas en ALTO, sumideros NPN), idx -> pin:

| idx | tabla | filas 0-5 |
|---|---|---|
| 0-5 | R | P2.0, P2.4, P2.7, P2.10, P1.6, P1.9 |
| 6-11 | G | P2.3, P2.6, P2.9, P2.12, P1.8, P1.11 |
| 12-17 | B | P2.1, P2.5, P2.8, P2.11, P1.7, P1.10 |

- Tablas de duty 126 B (6x21, celda=fila*21+col): R 0x200001F2, G 0x20000270, B 0x200002EE.
- Orden K582 (R,B,G por fila): C0,C1,C3 / C4,C5,C6 / C7,C8,C9 / C10,C11,C12 / B6,B7,B8 / B9,B10,B11. **Coincide exactamente con SN32F2XX_RGB_MATRIX_ROW_PINS de K582** (confirmacion independiente).
- Polaridad: PWM_OUTPUT_ACTIVE_HIGH (lineas), RGB_OUTPUT_ACTIVE_LOW (columnas). La config actual de qmk-alnilam usa RGB_OUTPUT_ACTIVE_HIGH: probablemente incorrecto.
- Escaneo de teclas EK3104 (0x26D0-0x2920): columnas P0.0-14/P1.0-5 en LOW, filas P2.15,P3.7-11 como entrada activa en bajo.
- Indicadores: byte 0x200007D4 -> bit0 P1.13, bit1 P1.14, bit2 P1.15, activos en BAJO; P1.12 cuarto LED.

## 2. Mapa de celdas LED de EK3104 (confianza alta)

Tabla column-major en 0x8560 (21 col x 6 filas, 0xFF = vacio). Valida con 0 discrepancias: **112 celdas**.

```
f0 #############.#######
f1 #####################
f2 #####################
f3 ##############...###.
f4 ##############.#.####
f5 #########.....###.##.
```
112 = 104 de K582 + (0,17..20) (4 indicadores probables) + (3,12),(4,1),(4,12),(5,7) (extras ISO). La lista 0x86F8 es un orden perimetral de efectos, no un mapa fisico. La fila inferior de LED no alinea con la de teclas del Alnilam (Space en (5,6)), asi que celda LED != celda de tecla en esa fila.

## 3. EK361W (confianza alta en columnas, media en lineas)

PFPA=0x1F (0x54C/0x550). Cargador 0x5174: halfwords 0-15 -> MR8-23, 16-20 -> MR0-4 => columnas LED = P0.8-15, P1.0-7, P1.8-12 (alt) = las columnas de teclas. Matriz compartida real. Lineas segun PATCH-NOTES (no re-verificadas): R P2.1,P2.5,P2.8,P2.11,P2.14,P1.15; G P2.0,P2.4,P2.7,P2.10,P1.13,P1.14; B P2.3,P2.6,P2.9,P2.12,P2.13,P3.3. Filas 0-3 iguales a EK3104; filas 4-5 distintas (y chocan con indicadores P1.13-15), lo que explica "solo 2 filas estables".

## 4. RK918 (confianza media)

- PFPA=0 (escrito en 0x400-0x404). ISR 0x7666 -> 0x6CE8.
- GPIO idem EK3104: P0.0-14 y P1.0-5 salida alta (0x6C5C), P1.6-11 (0x3F<<6) y P2 mascara 0x1FFB (0x6C7E/0x6C9C). Cargador 0x6AA2/0x6B26: 18 filas de 42 B (21 halfwords) desde 0x20000706, 0x2000082C, 0x20000952 a MR0-7, MR8-14, MR16-21. Es el mismo esquema que EK3104: **mismas columnas y mismas 18 lineas** (orden por linea inferido, no leido; desensamblado de switch con datos mezclados).
- Ademas tiene un bit-bang I2C (0xE8, SDA=P3.4, SCL=P3.3) a un chip LED externo; no es el camino PWM. Por eso "RK918 ilumina bien" es coherente con el esquema EK3104.

## 5. Reconciliacion con teclas (confianza baja)

- Columnas de teclas verificadas (Alnilam): P0.8-15, P1.0-12 (21 pines).
- Columnas LED EK3104/K582: P0.0-14, P1.0-5 (21 pines). Solapan 13: P0.8-14, P1.0-5. Solo-teclas 8: P0.15, P1.6-12. Solo-LED 8: P0.0-7. P1.6-11 son lineas LED y a la vez columnas de teclas 14-19.
- Hipotesis B (EK3104/K582): coincide con el hecho de que EK3104 ilumino todo. Hipotesis A (como EK361W: LED=columnas de teclas): no explicaria que EK3104 iluminara todo salvo que la placa multiplexe ambos. **No resoluble estaticamente.** Rating: B 65%, A 35%.
- Si B es cierta, las teclas (P0.8-15,P1.0-12) comparten pines con LED: hay que repartir en el tiempo (el driver SHARED_MATRIX de SonixQMK escanea teclas sobre las columnas LED; aqui habria que usar columnas LED = esas 21 pines, no las de teclas). Prueba empirica con probe.c.

## 6. Aritmetica de verificacion

- 21*6 = 126 celdas; 112 LED + 14 vacias = 126. OK.
- Lineas 18 = 3 colores x 6 filas; pines: P2.0-12 sin P2.2 = 12, + P1.6-11 = 6, total 18. OK.
- PWM canales 21 = 15 (P0.0-14) + 6 (P1.0-5); canal 15 saltado (MR15 no cargado). OK.
- 3 tablas x 126 = 378 B de duty; fuentes 0x2000036C.. + 0x7E = misma separacion (0x7E=126). OK.

## 7. Archivos (rgb-wiring/)

- config_variantB.h (recomendada), config_variantA.h (alternativa)
- led_map.h: g_led_config con 112 LED, indice = orden fila-mayor de celdas; x/y son de rejilla, NO fisicos. Mapeo tecla fisica -> LED requiere probe.
- led_cells.txt: indice -> (fila,col)
- probe.c: enciende una celda por pulsacion (fila*21+col) para mapear de verdad tras flashear.
