#include "drv_mq.h"

extern ADC_HandleTypeDef hadc1;

#define N_AVG 10

static uint16_t buf_gas[N_AVG], buf_smoke[N_AVG];
static uint8_t  pos, filled;
static uint16_t avg_gas, avg_smoke;

static uint16_t read_channel(uint32_t channel, uint16_t fallback)
{
  ADC_ChannelConfTypeDef cfg = {0};
  uint16_t value = fallback;

  cfg.Channel = channel;
  cfg.Rank = 1;
  cfg.SamplingTime = ADC_SAMPLETIME_480CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &cfg) != HAL_OK) return fallback;

  HAL_ADC_Start(&hadc1);
  if (HAL_ADC_PollForConversion(&hadc1, 2) == HAL_OK)   /* chi mat vai chuc us */
    value = (uint16_t)HAL_ADC_GetValue(&hadc1);
  HAL_ADC_Stop(&hadc1);
  return value;
}

/* Trung vi 5 lan doc: bo han cac gai nhieu don le (relay dong, Wi-Fi cua ESP) */
static uint16_t read_median(uint32_t channel, uint16_t fallback)
{
  uint16_t v[5];

  for (int i = 0; i < 5; i++) {
    uint16_t x = read_channel(channel, fallback);
    int j = i;
    while (j > 0 && v[j - 1] > x) { v[j] = v[j - 1]; j--; }
    v[j] = x;
  }
  return v[2];
}

void mq_task(void)
{
  static uint32_t t;

  if (HAL_GetTick() - t < 100) return;
  t = HAL_GetTick();

  buf_smoke[pos] = read_median(ADC_CHANNEL_4, avg_smoke);
  buf_gas[pos]   = read_median(ADC_CHANNEL_5, avg_gas);
  pos = (uint8_t)((pos + 1) % N_AVG);
  if (filled < N_AVG) filled++;

  uint32_t sg = 0, ss = 0;
  for (int i = 0; i < filled; i++) { sg += buf_gas[i]; ss += buf_smoke[i]; }
  avg_gas   = (uint16_t)(sg / filled);
  avg_smoke = (uint16_t)(ss / filled);
}

uint16_t mq_gas(void)   { return avg_gas; }
uint16_t mq_smoke(void) { return avg_smoke; }
