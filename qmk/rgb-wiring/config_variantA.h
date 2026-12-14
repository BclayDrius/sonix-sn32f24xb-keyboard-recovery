// Variant A (fallback): EK361W wiring; LED columns == key columns (P0.8-15,P1.0-12, PFPA=0x1F alt pins).
// Lines (R,B,G per row, from PATCH-NOTES decode, not re-verified): 
//   R: P2.1,P2.5,P2.8,P2.11,P2.14,P1.15  G: P2.0,P2.4,P2.7,P2.10,P1.13,P1.14  B: P2.3,P2.6,P2.9,P2.12,P2.13,P3.3
#define SN32F2XX_RGB_MATRIX_ROW_PINS { C1, C3, C0, C5, C6, C4, C8, C9, C7, C11, C12, C10, C14, C13, C2, D14, D3, D15 }
// Only 2 rows stable on stock EK361W => this variant is unconfirmed.
