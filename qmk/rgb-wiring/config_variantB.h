// Variant B (recommended): EK3104 / SonixQMK K582 wiring. Derived from EK3104 RGB ISR @0x746A.
// Color lines (18, order R,B,G per LED row as SonixQMK expects):
//   row0 P2.0,P2.1,P2.3  row1 P2.4,P2.5,P2.6  row2 P2.7,P2.8,P2.9
//   row3 P2.10,P2.11,P2.12 row4 P1.6,P1.7,P1.8 row5 P1.9,P1.10,P1.11
#define RGB_MATRIX_LED_COUNT 112
#define SN32F2XX_RGB_MATRIX_ROW_PINS { C0, C1, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, B6, B7, B8, B9, B10, B11 }
// 21 PWM column pins (EK3104: P0.0-14 and P1.0-5, channels 0-14,16-21, PFPA=0)
#define SN32F2XX_RGB_MATRIX_COL_PINS { A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, B0, B1, B2, B3, B4, B5 }
#define SN32F2XX_PWM_DIRECTION ROW2COL
#define SN32F2XX_PWM_OUTPUT_ACTIVE_LEVEL SN32F2XX_PWM_OUTPUT_ACTIVE_HIGH  // lines driven HIGH to enable (BSET)
#define SN32F2XX_RGB_OUTPUT_ACTIVE_LEVEL SN32F2XX_RGB_OUTPUT_ACTIVE_LOW   // columns pulled LOW by PWM
// Indicators P1.13-15 (B13-B15) active low.
// CAUTION: key columns on this PCB are P0.8-15,P1.0-12; they overlap LED columns on P0.8-14,P1.0-5.
// The driver's SHARED_MATRIX path scans keys on the LED column pins, so keys must be re-pinned to the
// same 21 pins/order OR hypothesis B is wrong for this PCB. Test with probe.c first.
