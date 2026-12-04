#ifndef DRV_RC522_H
#define DRV_RC522_H

#include "main.h"

uint8_t rc522_init(void);      /* soft reset + bat anten, tra ve thanh ghi version */
uint8_t rc522_version(void);   /* 0x91/0x92 = dung; 0x00/0xFF = sai day hoac mat nguon */

/* Goi moi 100 ms. Tra ve do dai UID (4 hoac 7) dung 1 lan cho moi lan ap the
   (rut ra hon 0,5 s roi ap lai thi bao lai); 0 neu khong co */
uint8_t rc522_read_uid(uint8_t uid[10]);

#endif
