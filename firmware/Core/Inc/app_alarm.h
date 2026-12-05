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
void          alarm_mute(void);
void          alarm_suppress_30m(void);
uint16_t      alarm_suppress_s(void);
alarm_state_t alarm_state(void);
uint8_t       alarm_is_muted(void);

#endif
