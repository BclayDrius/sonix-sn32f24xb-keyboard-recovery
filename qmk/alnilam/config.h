/* VSG Alnilam (Redragon K582-like PCB, SN32F240B). See README.md for what is verified and what is not. */
#pragma once

/* Shared key/LED matrix. Key scan on this board (verified with the stock EK361W firmware):
 * the selected column is driven HIGH, unselected columns are low, rows are read active HIGH.
 * The stock QMK scan is active low, so matrix_alnilam.c overrides the pin handling. */
#define RGB_MATRIX_LED_COUNT 106

/* RGB lines, order per LED row = R, B, G (driver expectation). Taken from the EK361W RGB driver decode:
 *   R rows0-5: P2.1  P2.5 P2.8 P2.11 P2.14 P1.15   G: P2.0 P2.4 P2.7 P2.10 P1.13 P1.14   B: P2.3 P2.6 P2.9 P2.12 P2.13 P3.3
 * P1.13-15 are the lock indicators here, so row4-G, row5-R, row5-G have no line. Those three channels are given
 * D14/D15/C2 (P3.14, P3.15, P2.2) as UNCONNECTED placeholders. RGB WIRING IS UNVERIFIED. */
#define SN32F2XX_RGB_MATRIX_ROW_PINS { C1, C3, C0,  C5, C6, C4,  C8, C9, C7,  C11, C12, C10,  C14, C13, C2,  D14, D3, D15 }

#define SN32F2XX_PWM_OUTPUT_ACTIVE_LEVEL SN32F2XX_PWM_OUTPUT_ACTIVE_HIGH
#define SN32F2XX_RGB_OUTPUT_ACTIVE_LEVEL SN32F2XX_RGB_OUTPUT_ACTIVE_HIGH

/* Static white, mid brightness, no effect cycling (solid_color is the only enabled effect). */
#define RGB_MATRIX_DEFAULT_ON true
#define RGB_MATRIX_DEFAULT_MODE RGB_MATRIX_SOLID_COLOR
#define RGB_MATRIX_DEFAULT_HUE 0
#define RGB_MATRIX_DEFAULT_SAT 0
#define RGB_MATRIX_DEFAULT_VAL 128
#define RGB_MATRIX_DEFAULT_SPD 127
