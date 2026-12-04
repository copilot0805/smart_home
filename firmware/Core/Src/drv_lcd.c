/* LCD ILI9341 240x320, bus FSMC 16 bit: Bank1 NE1, chan RS noi A19 (cau hinh nhu Lab 3).
   FSMC_RES = PC13, FSMC_BLK = PA8 (den nen) */
#include "drv_lcd.h"
#include "lcd_font.h"

#ifndef LCD_WR_CMD                       /* ban mo phong tren PC dinh nghia lai 3 macro nay */
#define LCD_WR_CMD(v)  (*(volatile uint16_t *)0x60000000u = (uint16_t)(v))   /* A19 = 0: lenh */
#define LCD_WR_DAT(v)  (*(volatile uint16_t *)0x60100000u = (uint16_t)(v))   /* A19 = 1: du lieu */
#define LCD_RD_DAT()   (*(volatile uint16_t *)0x60100000u)
#endif

/* { lenh, so tham so, tham so... }, ket thuc bang 0 */
static const uint8_t init_seq[] = {
  0xCF, 3, 0x00, 0xC1, 0x30,
  0xED, 4, 0x64, 0x03, 0x12, 0x81,
  0xE8, 3, 0x85, 0x00, 0x78,
  0xCB, 5, 0x39, 0x2C, 0x00, 0x34, 0x02,
  0xF7, 1, 0x20,
  0xEA, 2, 0x00, 0x00,
  0xC0, 1, 0x23,                 /* nguon */
  0xC1, 1, 0x10,
  0xC5, 2, 0x3E, 0x28,           /* VCOM */
  0xC7, 1, 0x86,
  0x36, 1, 0x08,                 /* huong doc 240x320, thu tu mau BGR (nhu Lab 3) */
  0x3A, 1, 0x55,                 /* 16 bit/pixel */
  0xB1, 2, 0x00, 0x18,
  0xB6, 3, 0x0A, 0xA2, 0x27,     /* chieu quet theo panel cua kit (SS = 1), sai la chu bi lat guong */
  0xF2, 1, 0x00,
  0x26, 1, 0x01,                 /* gamma */
  0xE0, 15, 0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00,
  0xE1, 15, 0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F,
  0
};

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  LCD_WR_CMD(0x2A);
  LCD_WR_DAT(x0 >> 8); LCD_WR_DAT(x0 & 0xFF);
  LCD_WR_DAT(x1 >> 8); LCD_WR_DAT(x1 & 0xFF);
  LCD_WR_CMD(0x2B);
  LCD_WR_DAT(y0 >> 8); LCD_WR_DAT(y0 & 0xFF);
  LCD_WR_DAT(y1 >> 8); LCD_WR_DAT(y1 & 0xFF);
  LCD_WR_CMD(0x2C);                              /* sau lenh nay la du lieu pixel */
}

void lcd_fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
  if (x >= LCD_WIDTH || y >= LCD_HEIGHT || w == 0 || h == 0) return;
  if (w > LCD_WIDTH - x)  w = (uint16_t)(LCD_WIDTH - x);
  if (h > LCD_HEIGHT - y) h = (uint16_t)(LCD_HEIGHT - y);

  set_window(x, y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
  for (uint32_t n = (uint32_t)w * h; n; n--) LCD_WR_DAT(color);
}

void lcd_clear(uint16_t color)
{
  lcd_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, color);
}

static void draw_char(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, uint8_t scale)
{
  if (c < 32 || c > 126) c = '?';
  const uint8_t *glyph = font8x16[c - 32];

  set_window(x, y, (uint16_t)(x + 8 * scale - 1), (uint16_t)(y + 16 * scale - 1));
  for (int row = 0; row < 16; row++) {
    for (int sy = 0; sy < scale; sy++) {
      for (int col = 0; col < 8; col++) {
        uint16_t px = (glyph[row] & (0x80 >> col)) ? fg : bg;
        for (int sx = 0; sx < scale; sx++) LCD_WR_DAT(px);
      }
    }
  }
}

void lcd_text(uint16_t x, uint16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t scale)
{
  if (scale == 0 || y + 16 * scale > LCD_HEIGHT) return;
  while (*s && x + 8 * scale <= LCD_WIDTH) {
    draw_char(x, y, *s++, fg, bg, scale);
    x = (uint16_t)(x + 8 * scale);
  }
}

uint16_t lcd_init(void)
{
  HAL_GPIO_WritePin(FSMC_BLK_GPIO_Port, FSMC_BLK_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(FSMC_RES_GPIO_Port, FSMC_RES_Pin, GPIO_PIN_RESET);
  HAL_Delay(10);
  HAL_GPIO_WritePin(FSMC_RES_GPIO_Port, FSMC_RES_Pin, GPIO_PIN_SET);
  HAL_Delay(120);

  LCD_WR_CMD(0xD3);                              /* doc ma IC */
  (void)LCD_RD_DAT();                            /* byte gia */
  (void)LCD_RD_DAT();                            /* 0x00 */
  uint16_t id = (uint16_t)((LCD_RD_DAT() & 0xFF) << 8);
  id |= (uint16_t)(LCD_RD_DAT() & 0xFF);

  for (const uint8_t *p = init_seq; *p; ) {
    LCD_WR_CMD(*p++);
    for (uint8_t n = *p++; n; n--) LCD_WR_DAT(*p++);
  }
  LCD_WR_CMD(0x11);                              /* thoat sleep */
  HAL_Delay(120);
  LCD_WR_CMD(0x29);                              /* bat hien thi */

  lcd_clear(LCD_BLACK);
  HAL_GPIO_WritePin(FSMC_BLK_GPIO_Port, FSMC_BLK_Pin, GPIO_PIN_SET);
  return id;
}
