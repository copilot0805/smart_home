#include <string.h>
#include <stdlib.h>
#include "drv_rtc.h"

extern I2C_HandleTypeDef hi2c1;

#define RTC_DEV     0xD0u
#define REG_STATUS  0x0Fu
#define OSF         0x80u        /* dao dong tung dung: gio khong con tin duoc */

static uint8_t from_bcd(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t to_bcd(uint8_t v)   { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

uint8_t rtc_read(rtc_time_t *t)
{
  uint8_t r[7], st;

  if (HAL_I2C_Mem_Read(&hi2c1, RTC_DEV, 0x00, I2C_MEMADD_SIZE_8BIT, r, 7, 20) != HAL_OK) return 0;
  if (HAL_I2C_Mem_Read(&hi2c1, RTC_DEV, REG_STATUS, I2C_MEMADD_SIZE_8BIT, &st, 1, 20) != HAL_OK) return 0;
  if (st & OSF) return 0;

  t->sec = from_bcd(r[0] & 0x7F);
  t->min = from_bcd(r[1] & 0x7F);
  if (r[2] & 0x40) {                              /* che do 12 gio */
    t->hour = (uint8_t)(from_bcd(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0));
  } else {
    t->hour = from_bcd(r[2] & 0x3F);
  }
  t->day = from_bcd(r[4] & 0x3F);
  t->month = from_bcd(r[5] & 0x1F);
  t->year = from_bcd(r[6]);

  return t->sec < 60 && t->min < 60 && t->hour < 24 &&
         t->day >= 1 && t->day <= 31 && t->month >= 1 && t->month <= 12;
}

uint8_t rtc_set(const rtc_time_t *t)
{
  uint8_t r[7] = { to_bcd(t->sec), to_bcd(t->min), to_bcd(t->hour), 1,
                   to_bcd(t->day), to_bcd(t->month), to_bcd(t->year) };
  uint8_t st;

  if (HAL_I2C_Mem_Write(&hi2c1, RTC_DEV, 0x00, I2C_MEMADD_SIZE_8BIT, r, 7, 20) != HAL_OK) return 0;
  if (HAL_I2C_Mem_Read(&hi2c1, RTC_DEV, REG_STATUS, I2C_MEMADD_SIZE_8BIT, &st, 1, 20) != HAL_OK) return 0;
  st &= (uint8_t)~OSF;
  return HAL_I2C_Mem_Write(&hi2c1, RTC_DEV, REG_STATUS, I2C_MEMADD_SIZE_8BIT, &st, 1, 20) == HAL_OK;
}

/* So sanh theo nam, thang, ngay, gio, phut, giay (dung thu tu trong struct) */
static int compare(const rtc_time_t *a, const rtc_time_t *b)
{
  return memcmp(a, b, sizeof *a);
}

/* __DATE__ = "Mmm dd yyyy", __TIME__ = "hh:mm:ss" */
static void build_time(rtc_time_t *t)
{
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char *d = __DATE__, *h = __TIME__;
  char m[4] = { d[0], d[1], d[2], 0 };

  t->month = (uint8_t)((strstr(months, m) - months) / 3 + 1);
  t->day = (uint8_t)atoi(d + 4);
  t->year = (uint8_t)(atoi(d + 7) % 100);
  t->hour = (uint8_t)atoi(h);
  t->min = (uint8_t)atoi(h + 3);
  t->sec = (uint8_t)atoi(h + 6);
}

void rtc_init(void)
{
  rtc_time_t now, built;

  build_time(&built);
  if (!rtc_read(&now) || compare(&now, &built) < 0) rtc_set(&built);
}
