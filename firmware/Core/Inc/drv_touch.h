#ifndef DRV_TOUCH_H
#define DRV_TOUCH_H

#include "main.h"

/* Can chinh luu o 32 byte dau cua trang cuoi EEPROM (0xFF80).
   Module luu the/ma PIN sau nay khong duoc dung vung 0xFF80..0xFFFF */

void    touch_init(void);                                /* nap can chinh tu EEPROM neu co */
uint8_t touch_pressed(void);                             /* 1 = dang co tay tren man hinh */
uint8_t touch_read_raw(uint16_t *rx, uint16_t *ry);      /* gia tri tho 0..4095; 0 = khong cham */
uint8_t touch_to_screen(uint16_t rx, uint16_t ry, uint16_t *x, uint16_t *y); /* 0 = gia tri hong */
uint8_t touch_read(uint16_t *x, uint16_t *y);            /* gop 2 ham tren, ra toa do pixel */

/* Tinh he so tu 3 diem (khong thang hang) va luu EEPROM. 0 = 3 diem khong hop le */
uint8_t touch_calibrate(const uint16_t raw[3][2], const uint16_t scr[3][2]);

#endif
