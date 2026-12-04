#ifndef DRV_BUZZER_H
#define DRV_BUZZER_H

#include "main.h"

/* Coi tren kit (PF8 = TIM13_CH1), khong chan vong lap.
   Tu cau hinh TIM13 nen khong can doi gi trong CubeMX. */
void    buzzer_init(void);
void    buzzer_task(void);      /* goi lien tuc de coi tu tat */
void    buzzer_beep(uint16_t freq_hz, uint16_t on_ms, uint16_t off_ms, uint8_t count);
void    buzzer_off(void);
uint8_t buzzer_busy(void);

void buzzer_key(void);          /* nhan phim: tich ngan */
void buzzer_ok(void);           /* thanh cong: 2 tieng cao */
void buzzer_error(void);        /* sai: 1 tieng tram dai */
void buzzer_lockout(void);      /* khoa ban phim: keu ngat quang 4 s */

#endif
