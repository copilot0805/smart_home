#ifndef DRV_RELAY_H
#define DRV_RELAY_H

#include "main.h"

/* Relay 1 = chot cua (PD2), relay 2 = den 1 (PF11), relay 3 = den 2 (PD6) */
#define LOCK_PULSE_MS   3000u   /* chot hut 3 s roi tu nha */
#define LOCK_REST_MS    5000u   /* nghi it nhat 5 s giua hai lan hut */

void    relay_init(void);
void    relay_task(void);                      /* goi lien tuc trong vong lap */
void    relay_light_set(uint8_t n, uint8_t on); /* n = 1 hoac 2 */
void    relay_light_toggle(uint8_t n);
uint8_t relay_light_get(uint8_t n);
uint8_t relay_lock_pulse(void);                /* 0 = bi tu choi (dang hut/dang nghi) */
uint8_t relay_lock_is_on(void);

#endif
