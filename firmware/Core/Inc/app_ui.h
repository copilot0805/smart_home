#ifndef APP_UI_H
#define APP_UI_H

#include "main.h"

typedef enum { UI_INFO, UI_GOOD, UI_WARN, UI_BAD } ui_level_t;

/* Man hinh LCD va menu bang 16 phim tren kit:
   man chinh:  ^ den 1,  v den 2,  > vao menu,  B tat coi
   trong menu: ^ v chon, E dong y, B quay lai / xoa so
   moi luc:    < mo cua tu trong */
void    ui_init(void);
void    ui_task(void);                                 /* goi lien tuc */
void    ui_key(char k);                                /* ky tu tu keys16_label() */
void    ui_toast(const char *msg, ui_level_t level);   /* thong bao 3 giay */

uint8_t ui_wants_card(void);                           /* dang cho the de them/xoa */
void    ui_card(const uint8_t *uid, uint8_t len);

#endif
