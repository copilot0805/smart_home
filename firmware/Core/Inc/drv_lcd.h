#ifndef DRV_LCD_H
#define DRV_LCD_H

#include "main.h"

#define LCD_WIDTH    240        /* man hinh doc */
#define LCD_HEIGHT   320

/* Mau RGB565 */
#define LCD_BLACK    0x0000
#define LCD_WHITE    0xFFFF
#define LCD_RED      0xF800
#define LCD_GREEN    0x07E0
#define LCD_BLUE     0x001F
#define LCD_YELLOW   0xFFE0
#define LCD_CYAN     0x07FF

/* Goi 1 lan sau MX_FSMC_Init. Tra ve ma IC man hinh: 0x9341 la bus FSMC thong */
uint16_t lcd_init(void);
void     lcd_clear(uint16_t color);
void     lcd_fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
/* Chu 8x16 nhan he so scale; chi ASCII (khong dau) */
void     lcd_text(uint16_t x, uint16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t scale);

#endif
