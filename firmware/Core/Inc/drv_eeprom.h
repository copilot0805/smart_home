#ifndef DRV_EEPROM_H
#define DRV_EEPROM_H

#include "main.h"

/* AT24C512 tren I2C1 (dia chi 0xA0). 0xFF80..0xFFFF danh cho can chinh cam ung.
   Tra ve 1 = thanh cong */
uint8_t ee_read(uint16_t addr, void *buf, uint16_t len);
uint8_t ee_write(uint16_t addr, const void *buf, uint16_t len);   /* cho ghi xong (vai ms) */

#endif
