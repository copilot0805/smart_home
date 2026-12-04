#ifndef DRV_KEYS16_H
#define DRV_KEYS16_H

#include "main.h"

/* 16 nut tren kit (2 x 74HC165). Goi lien tuc.
   Tra ve so nut 1..16 (theo ten BTN_x tren so do) khi vua nhan; 0 neu khong */
uint8_t keys16_task(void);

/* Nhan tren ban phim: 1 2 3 ^ / 4 5 6 v / 7 8 9 > / E 0 B <
   So BTN_x theo vi tri: 1 2 3 4 / 8 7 6 5 / 9 10 11 12 / 16 15 14 13 */
#define KEY16_UP     'U'
#define KEY16_DOWN   'D'
#define KEY16_RIGHT  'R'
#define KEY16_LEFT   'L'
#define KEY16_BACK   'B'
#define KEY16_ENTER  'E'

char keys16_label(uint8_t btn);   /* btn 1..16 -> '0'..'9' hoac KEY16_x; 0 neu sai */

#endif
