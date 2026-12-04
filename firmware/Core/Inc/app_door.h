#ifndef APP_DOOR_H
#define APP_DOOR_H

#include "main.h"

/* Cua: ban phim 3x4 ngoai cua ( * bat dau, # xac nhan ), the RFID, nut mo tu trong */
void    door_task(void);
void    door_key(char k);                              /* phim 3x4 */
void    door_card(const uint8_t *uid, uint8_t len);    /* the vua quet */
void    door_inside_open(void);                        /* nut < tren kit */

/* Lenh tu app (qua ESP). Sai ma 5 lan thi khoa lenh tu app 60 s */
typedef enum { DOOR_OK, DOOR_ERR, DOOR_BUSY } door_res_t;   /* BUSY = chot dang nghi */
door_res_t door_app_unlock(const char *code);
door_res_t door_app_setpin(const char *old_code, const char *new_code);

int8_t  door_entry_len(void);     /* -1 = chua bam *, 0..6 = so chu so da go */
uint8_t door_lockout_s(void);     /* so giay ban phim con bi khoa, 0 = khong khoa */

#endif
