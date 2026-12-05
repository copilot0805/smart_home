#ifndef LINK_ESP_H
#define LINK_ESP_H

#include "main.h"
#include "drv_store.h"   /* evt_t, src_t */

/* Noi voi ESP8266 qua USART2, 115200, dong chu ASCII ket thuc \n.
   STM32 gui:  ENV:<t x10>,<h x10>,<gas>,<khoi>,<giay khoi dong con lai>   (moi 2 s)
               STATE:<den1>,<den2>,<chot dang mo>,<bao dong>               (khi doi, va moi 10 s)
               EVT:<so thu tu>,<ten>[,<nguon>]                             (gui lai toi khi co ACK)
               RES:<id>,OK|ERR|BUSY                                        (tra loi moi CMD)
               PIN:<so>,<ma cu>,<ma moi>          (ma vua doi tren kit, gui lai toi khi co PINRES)
   ESP gui:    ACK:<so thu tu>   NET:<0|1>   PINRES:<so>,OK|ERR|OFF
               CMD:<id>,LIGHT,<1|2>,<0|1>   CMD:<id>,MUTE
               CMD:<id>,UNMUTE              CMD:<id>,SAFE   (SAFE = chi tat coi nhu MUTE)
               CMD:<id>,UNLOCK,<ma>
               CMD:<id>,SETPIN,<cu>,<moi>
   Dong khac (vi du dong go loi bat dau bang #) bi bo qua.
   gas, khoi la muc 0..500 cho app (khong phai ppm): 20 = sach, 120 = canh bao, 200 = bao dong.
   De trong = chua co so do (cam bien loi, hoac MQ dang khoi dong).
   <id> dai toi da 40 ky tu. */

void    link_init(void);                       /* cap nguon ESP (PF10), bat nhan */
void    link_task(void);                       /* goi lien tuc */
void    link_event(evt_t type, src_t src);     /* xep hang mot su kien */
void    link_pin_changed(const char *old_code, const char *new_code);  /* doi ma tren kit */
uint8_t link_pin_unsynced(void);               /* 1 = app chua nhan ma moi */
uint8_t link_wifi_ok(void);                    /* 1 = ESP dang noi duoc server */

uint16_t link_level(uint16_t adc, uint16_t base, uint16_t warn, uint16_t alarm);
uint16_t link_gas_level(void);
uint16_t link_smoke_level(void);
uint16_t link_warmup_s(void);
uint8_t  link_sht_ok(void);

#endif
