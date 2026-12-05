/* Coi PWM tren PF8 = TIM13_CH1 (nhu Lab 6), cau hinh bang thanh ghi */
#include "drv_buzzer.h"

#define TICK_HZ  1000000u       /* bo dem chay 1 MHz */

static uint16_t on_time, off_time;
static uint8_t  remain;         /* so tieng con lai */
static uint8_t  sounding;
static uint32_t t0;

static void tone(uint8_t on)
{
  TIM13->CCR1 = on ? (TIM13->ARR + 1u) / 2u : 0u;     /* 50 % hoac tat han */
}

void buzzer_init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_TIM13_CLK_ENABLE();

  uint32_t clk = HAL_RCC_GetPCLK1Freq();
  if (RCC->CFGR & RCC_CFGR_PPRE1_2) clk *= 2u;       /* APB1 bi chia thi timer chay gap doi */

  TIM13->PSC = clk / TICK_HZ - 1u;
  TIM13->ARR = TICK_HZ / 1000u - 1u;
  TIM13->CCR1 = 0;
  TIM13->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;   /* PWM mode 1 */
  TIM13->CCER = TIM_CCER_CC1E;
  TIM13->EGR = TIM_EGR_UG;
  TIM13->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;

  g.Pin = BUZZER_Pin;
  g.Mode = GPIO_MODE_AF_PP;
  g.Pull = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  g.Alternate = GPIO_AF9_TIM13;
  HAL_GPIO_Init(BUZZER_GPIO_Port, &g);
  remain = 0;
}

void buzzer_beep(uint16_t freq_hz, uint16_t on_ms, uint16_t off_ms, uint8_t count)
{
  if (freq_hz < 100 || count == 0) return;

  TIM13->ARR = TICK_HZ / freq_hz - 1u;
  on_time = on_ms;
  off_time = off_ms;
  remain = count;
  sounding = 1;
  t0 = HAL_GetTick();
  tone(1);
  TIM13->EGR = TIM_EGR_UG;                           /* ap dung ngay */
}

void buzzer_off(void)
{
  remain = 0;
  sounding = 0;
  tone(0);
}

uint8_t buzzer_busy(void)
{
  return remain != 0;
}

void buzzer_task(void)
{
  if (!remain) return;

  uint32_t now = HAL_GetTick();
  if (sounding && now - t0 >= on_time) {
    tone(0);
    sounding = 0;
    t0 = now;
    remain--;
  } else if (!sounding && now - t0 >= off_time) {
    tone(1);
    sounding = 1;
    t0 = now;
  }
}

void buzzer_key(void)     { if (remain <= 1) buzzer_beep(2000, 30, 0, 1); }  /* khong cat chuoi bao */
void buzzer_ok(void)      { buzzer_beep(2000, 100, 80, 2); }
void buzzer_error(void)   { buzzer_beep(500, 600, 0, 1); }
void buzzer_lockout(void) { buzzer_beep(1000, 200, 200, 10); }
