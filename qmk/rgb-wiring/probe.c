// LED probe: lights ONE cell (row*21+col) white; step with any key. Add to keymap.c after flash.
// Needs RGB_MATRIX_LED_COUNT >= 126 with identity matrix_co (cell id == led index).
#include QMK_KEYBOARD_H
static uint8_t probe = 0;
bool process_record_user(uint16_t kc, keyrecord_t *r) { if (r->event.pressed) probe = (probe + 1) % 126; return true; }
bool rgb_matrix_indicators_user(void) {
    rgb_matrix_set_color_all(0, 0, 0);
    rgb_matrix_set_color(probe, 255, 255, 255);
    return false;
}
