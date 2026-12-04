#include "drv_relay.h"

/* Module relay kich muc thap, chan STM32 open-drain: RESET = dong, SET = nha */
#define RELAY_ON    GPIO_PIN_RESET
#define RELAY_OFF   GPIO_PIN_SET

static uint8_t  light[2];
static uint8_t  lock_on;
static uint8_t  lock_used;
static uint32_t lock_time;   /* luc dong, hoac luc nha */

void relay_light_set(uint8_t n, uint8_t on)
{
  GPIO_PinState s = on ? RELAY_ON : RELAY_OFF;

  if (n == 1)      HAL_GPIO_WritePin(RELAY_L1_GPIO_Port, RELAY_L1_Pin, s);
  else if (n == 2) HAL_GPIO_WritePin(RELAY_L2_GPIO_Port, RELAY_L2_Pin, s);
  else return;

  light[n - 1] = on ? 1 : 0;
}

/* Chan relay bat buoc la open-drain. Tu cau hinh o day de du CubeMX dat sai
   (push-pull, muc Low) thi chot van duoc nha, khong bi cap dien lien tuc */
static void pin_open_drain(GPIO_TypeDef *port, uint16_t pin)
{
  GPIO_InitTypeDef g = {0};

  HAL_GPIO_WritePin(port, pin, RELAY_OFF);       /* dat muc nha truoc khi doi che do */
  g.Pin = pin;
  g.Mode = GPIO_MODE_OUTPUT_OD;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(port, &g);
}

void relay_init(void)
{
  pin_open_drain(RELAY_LOCK_GPIO_Port, RELAY_LOCK_Pin);
  pin_open_drain(RELAY_L1_GPIO_Port, RELAY_L1_Pin);
  pin_open_drain(RELAY_L2_GPIO_Port, RELAY_L2_Pin);
  relay_light_set(1, 0);
  relay_light_set(2, 0);
  lock_on = 0;
  lock_used = 0;
}

uint8_t relay_light_get(uint8_t n)
{
  return (n == 1 || n == 2) ? light[n - 1] : 0;
}

void relay_light_toggle(uint8_t n)
{
  relay_light_set(n, !relay_light_get(n));
}

uint8_t relay_lock_pulse(void)
{
  if (lock_on) return 0;
  if (lock_used && HAL_GetTick() - lock_time < LOCK_REST_MS) return 0;

  HAL_GPIO_WritePin(RELAY_LOCK_GPIO_Port, RELAY_LOCK_Pin, RELAY_ON);
  lock_on = 1;
  lock_used = 1;
  lock_time = HAL_GetTick();
  return 1;
}

void relay_task(void)
{
  if (lock_on && HAL_GetTick() - lock_time >= LOCK_PULSE_MS) {
    HAL_GPIO_WritePin(RELAY_LOCK_GPIO_Port, RELAY_LOCK_Pin, RELAY_OFF);
    lock_on = 0;
    lock_time = HAL_GetTick();
  }
}

uint8_t relay_lock_is_on(void)
{
  return lock_on;
}
