#ifndef DRV_RTC_H
#define DRV_RTC_H

#include "main.h"

typedef struct {
  uint8_t year;          /* 0..99 (2000+) */
  uint8_t month, day;
  uint8_t hour, min, sec;
} rtc_time_t;

/* DS3231 tren I2C1. rtc_init: neu dong ho mat gio hoac cham hon luc bien dich
   thi dat lai theo gio bien dich */
void    rtc_init(void);
uint8_t rtc_read(rtc_time_t *t);          /* 0 = loi doc hoac gio khong hop le */
uint8_t rtc_set(const rtc_time_t *t);

#endif
