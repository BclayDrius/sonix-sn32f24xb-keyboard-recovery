// Active-high matrix scan for the VSG Alnilam: selected column driven HIGH, rows read HIGH = pressed.
// Rows use the SN32 "input, no pull-up, Schmitt" mode: the SN32 HAL has no internal pull-down, so this assumes the PCB
// has external pull-downs on the row lines (the stock EK361W firmware also reads them without enabling a pull-down).
#include "quantum.h"
#include "matrix.h"
#include "gpio.h"
#include "wait.h"

static const pin_t col_pins_a[MATRIX_COLS]        = MATRIX_COL_PINS;
static const pin_t row_pins_a[MATRIX_ROWS_PER_HAND] = MATRIX_ROW_PINS;

void matrix_init_pins(void) {
    for (uint8_t c = 0; c < MATRIX_COLS; c++) {
        gpio_set_pin_output(col_pins_a[c]);
        gpio_write_pin_low(col_pins_a[c]);
    }
    for (uint8_t r = 0; r < MATRIX_ROWS_PER_HAND; r++) {
        palSetLineMode(row_pins_a[r], PAL_MODE_INPUT);
    }
}

void matrix_read_rows_on_col(matrix_row_t current_matrix[], uint8_t current_col, matrix_row_t row_shifter) {
    bool key_pressed = false;
    gpio_set_pin_output(col_pins_a[current_col]);
    gpio_write_pin_high(col_pins_a[current_col]);
    matrix_output_select_delay();
    for (uint8_t r = 0; r < MATRIX_ROWS_PER_HAND; r++) {
        if (gpio_read_pin(row_pins_a[r])) {
            current_matrix[r] |= row_shifter;
            key_pressed = true;
        } else {
            current_matrix[r] &= ~row_shifter;
        }
    }
    gpio_write_pin_low(col_pins_a[current_col]);
    matrix_output_unselect_delay(current_col, key_pressed);
}
