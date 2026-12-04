#include "drv_keypad3x4.h"

static GPIO_TypeDef * const row_port[4] = { KP_R1_GPIO_Port, KP_R2_GPIO_Port, KP_R3_GPIO_Port, KP_R4_GPIO_Port };
static const uint16_t       row_pin[4]  = { KP_R1_Pin,       KP_R2_Pin,       KP_R3_Pin,       KP_R4_Pin };
static GPIO_TypeDef * const col_port[3] = { KP_C1_GPIO_Port, KP_C2_GPIO_Port, KP_C3_GPIO_Port };
static const uint16_t       col_pin[3]  = { KP_C1_Pin,       KP_C2_Pin,       KP_C3_Pin };

static const char keymap[4][3] = {
  { '1', '2', '3' },
  { '4', '5', '6' },
  { '7', '8', '9' },
  { '*', '0', '#' },
};

static void settle(void)
{
  for (volatile int i = 0; i < 20; i++) { }
}

static char scan(void)
{
  char found = 0;

  for (int r = 0; r < 4; r++) {
    HAL_GPIO_WritePin(row_port[r], row_pin[r], GPIO_PIN_RESET);
    settle();
    for (int c = 0; c < 3; c++) {
      if (HAL_GPIO_ReadPin(col_port[c], col_pin[c]) == GPIO_PIN_RESET) found = keymap[r][c];
    }
    HAL_GPIO_WritePin(row_port[r], row_pin[r], GPIO_PIN_SET);
  }
  return found;
}

char keypad_task(void)
{
  static uint32_t t;
  static char last, stable;
  static uint8_t count;

  if (HAL_GetTick() - t < 10) return 0;      /* quet moi 10 ms */
  t = HAL_GetTick();

  char k = scan();
  if (k != last) { last = k; count = 0; return 0; }
  if (count < 2) { count++; return 0; }      /* chong doi: 3 lan giong nhau */
  if (k != stable) { stable = k; return k; }
  return 0;
}
