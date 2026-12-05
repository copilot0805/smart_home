#ifndef APP_ALARM_H
#define APP_ALARM_H

#include "main.h"

typedef enum {
  ALARM_SAFE = 0,
  ALARM_WARN = 1,
  ALARM_GAS = 2,
  ALARM_FIRE = 3,
  ALARM_FAULT = 4
} alarm_state_t;

void          alarm_init(void);
void          alarm_task(void);
void          alarm_mute(void);            /* tat coi, KHONG xoa bao dong */
void          alarm_unmute(void);          /* bat lai coi */
uint8_t       alarm_toggle_mute(void);     /* phim B: 0 = khong co gi, 1 = vua tat, 2 = vua bat lai */
alarm_state_t alarm_state(void);
uint8_t       alarm_is_muted(void);

#endif
