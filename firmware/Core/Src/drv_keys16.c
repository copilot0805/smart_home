#include "drv_keys16.h"

static void delay_short(void)
{
  for (volatile int i = 0; i < 5; i++) { }
}

/* bit (n-1) = 1 nghia la BTN_n dang nhan */
static uint16_t read_raw(void)
{
  uint16_t mask = 0;

  HAL_GPIO_WritePin(KEY_LOAD_GPIO_Port, KEY_LOAD_Pin, GPIO_PIN_RESET);
  delay_short();
  HAL_GPIO_WritePin(KEY_LOAD_GPIO_Port, KEY_LOAD_Pin, GPIO_PIN_SET);
  delay_short();

  for (int n = 16; n >= 1; n--) {            /* BTN_16 ra truoc */
    if (HAL_GPIO_ReadPin(KEY_DATA_GPIO_Port, KEY_DATA_Pin) == GPIO_PIN_RESET)
      mask |= (uint16_t)(1u << (n - 1));
    HAL_GPIO_WritePin(KEY_CLK_GPIO_Port, KEY_CLK_Pin, GPIO_PIN_SET);
    delay_short();
    HAL_GPIO_WritePin(KEY_CLK_GPIO_Port, KEY_CLK_Pin, GPIO_PIN_RESET);
    delay_short();
  }
  return mask;
}

uint8_t keys16_task(void)
{
  static uint32_t t;
  static uint16_t last, stable;

  if (HAL_GetTick() - t < 20) return 0;      /* quet moi 20 ms */
  t = HAL_GetTick();

  uint16_t m = read_raw();
  if (m != last) { last = m; return 0; }     /* chong doi */

  uint16_t pressed = (uint16_t)(m & ~stable);
  stable = m;
  for (int i = 0; i < 16; i++) {
    if (pressed & (1u << i)) return (uint8_t)(i + 1);
  }
  return 0;
}

char keys16_label(uint8_t btn)
{
  static const char label[16] = {            /* theo thu tu BTN_1..BTN_16 */
    '1', '2', '3', KEY16_UP,                 /* BTN_1..4   */
    KEY16_DOWN, '6', '5', '4',               /* BTN_5..8   */
    '7', '8', '9', KEY16_RIGHT,              /* BTN_9..12  */
    KEY16_LEFT, KEY16_BACK, '0', KEY16_ENTER /* BTN_13..16 */
  };
  return (btn >= 1 && btn <= 16) ? label[btn - 1] : 0;
}
