/* Chuong trinh thu day noi. Gia tri hien tren LCD, xem them bang Live Expressions: bien "dbg".
   Phim 3x4:  1 = den 1,  2 = den 2,  3 = hut chot 3 s,  * = xoa man hinh
   Cam ung:   cham de ve diem;  giu tay tren man hinh khi bam RESET de can chinh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_test.h"
#include "main.h"
#include "drv_relay.h"
#include "drv_keypad3x4.h"
#include "drv_keys16.h"
#include "drv_mq.h"
#include "drv_rc522.h"
#include "drv_shtc3.h"
#include "drv_lcd.h"
#include "drv_touch.h"

typedef struct {
  char     key3x4;        /* phim 3x4 vua bam */
  uint8_t  key16;         /* nut tren kit vua bam: 1..16 */
  uint16_t gas_mq2;       /* 0..4095 */
  uint16_t smoke_mq135;
  uint8_t  rc522_ver;     /* 145 (0x91) hoac 146 (0x92) la tot */
  uint8_t  uid[10];
  uint8_t  uid_len;
  uint32_t card_count;
  int16_t  temp_x10;
  int16_t  humi_x10;
  uint32_t sht_ok;
  uint32_t sht_err;
  uint8_t  light1, light2, lock;
  uint16_t lcd_id;        /* 37697 (0x9341) la bus FSMC thong */
  uint8_t  touch;         /* 1 = dang cham */
  uint16_t raw_x, raw_y;  /* gia tri tho cua cam ung */
  uint16_t scr_x, scr_y;  /* toa do pixel */
} debug_t;

volatile debug_t dbg;

#define ROWS  20          /* 320 / 16 */
#define COLS  30          /* 240 / 8 */

static char shown[ROWS][COLS + 1];    /* noi dung dang co tren man hinh */

/* ---- can chinh cam ung ---- */

static void draw_cross(uint16_t x, uint16_t y, uint16_t color)
{
  lcd_fill((uint16_t)(x - 10), y, 21, 1, color);
  lcd_fill(x, (uint16_t)(y - 10), 1, 21, color);
}

/* Doi nha tay roi doi cham vao dau +. 0 = qua 15 s */
static uint8_t wait_point(uint16_t *rx, uint16_t *ry)
{
  uint32_t t0 = HAL_GetTick();
  uint16_t x, y;

  while (touch_pressed()) {
    if (HAL_GetTick() - t0 > 15000) return 0;
  }
  HAL_Delay(200);
  while (HAL_GetTick() - t0 <= 15000) {
    if (!touch_read_raw(&x, &y)) continue;
    HAL_Delay(50);                              /* cho ngon tay an on dinh */
    if (touch_read_raw(rx, ry) && abs((int)*rx - x) < 60 && abs((int)*ry - y) < 60)
      return 1;                                 /* hai lan doc phai khop nhau */
  }
  return 0;
}

/* Chi chay luc khoi dong nen duoc phep dung cho */
static void calibrate(void)
{
  static const uint16_t scr[3][2] = { { 20, 40 }, { 220, 160 }, { 40, 280 } };
  uint16_t raw[3][2];
  const char *result = "Bo qua (het gio)";

  lcd_clear(LCD_BLACK);
  lcd_text(0, 0, "Can chinh: cham vao dau +", LCD_WHITE, LCD_BLACK, 1);

  int i = 0;
  for (; i < 3; i++) {
    draw_cross(scr[i][0], scr[i][1], LCD_YELLOW);
    if (!wait_point(&raw[i][0], &raw[i][1])) break;
    draw_cross(scr[i][0], scr[i][1], LCD_GREEN);
  }
  if (i == 3) result = touch_calibrate(raw, scr) ? "Da can chinh xong" : "Loi, hay lam lai";

  lcd_text(0, 304, result, LCD_WHITE, LCD_BLACK, 1);
  HAL_Delay(1500);
}

/* ---- man hinh thu ---- */

static void screen_clear(void)
{
  lcd_clear(LCD_BLACK);
  memset(shown, 0, sizeof shown);
}

/* Moi lan goi chi ve toi da 1 dong (va chi khi dong do doi) de vong lap khong bi giu lau */
static void screen_task(void)
{
  static uint8_t row;
  char s[48] = "";
  char line[COLS + 1];
  uint16_t color = LCD_WHITE;

  switch (row) {
  case 0:  snprintf(s, sizeof s, "SMART HOME - TEST"); color = LCD_YELLOW; break;
  case 1:  snprintf(s, sizeof s, "LCD %04X    RC522 %02X", dbg.lcd_id, dbg.rc522_ver); break;
  case 3:  snprintf(s, sizeof s, "Phim 3x4 : %c", dbg.key3x4 ? dbg.key3x4 : '-'); break;
  case 4:  snprintf(s, sizeof s, "Phim 4x4 : %u", dbg.key16); break;
  case 6:  snprintf(s, sizeof s, "Gas  MQ2  : %4u", dbg.gas_mq2); break;
  case 7:  snprintf(s, sizeof s, "Khoi MQ135: %4u", dbg.smoke_mq135); break;
  case 8:  snprintf(s, sizeof s, "Nhiet do  : %d.%d C", dbg.temp_x10 / 10, dbg.temp_x10 % 10); break;
  case 9:  snprintf(s, sizeof s, "Do am     : %d.%d %%", dbg.humi_x10 / 10, dbg.humi_x10 % 10); break;
  case 10: snprintf(s, sizeof s, "RS485 ok %lu  loi %lu",
                    (unsigned long)dbg.sht_ok, (unsigned long)dbg.sht_err); break;
  case 12: {
    int n = snprintf(s, sizeof s, "The:");
    for (int i = 0; i < dbg.uid_len; i++) n += snprintf(s + n, sizeof s - n, " %02X", dbg.uid[i]);
    break;
  }
  case 13: snprintf(s, sizeof s, "So lan quet: %lu", (unsigned long)dbg.card_count); break;
  case 15: snprintf(s, sizeof s, "Den1 %s Den2 %s Chot %s", dbg.light1 ? "ON " : "OFF",
                    dbg.light2 ? "ON " : "OFF", dbg.lock ? "ON " : "OFF"); break;
  case 17: snprintf(s, sizeof s, "Cham %u  tho %4u %4u", dbg.touch, dbg.raw_x, dbg.raw_y); break;
  case 18: snprintf(s, sizeof s, "Toa do     %3u %3u", dbg.scr_x, dbg.scr_y); break;
  case 19: snprintf(s, sizeof s, "Giu cham+RESET: can chinh"); color = LCD_CYAN; break;
  default: break;
  }

  snprintf(line, sizeof line, "%-30.30s", s);
  if (strcmp(line, shown[row]) != 0) {
    strcpy(shown[row], line);
    lcd_text(0, (uint16_t)(row * 16), line, color, LCD_BLACK, 1);
  }
  row = (uint8_t)((row + 1) % ROWS);
}

static void touch_task(void)
{
  static uint32_t t;
  uint16_t rx, ry, x, y;

  if (HAL_GetTick() - t < 20) return;
  t = HAL_GetTick();

  dbg.touch = touch_read_raw(&rx, &ry);
  if (!dbg.touch) return;
  dbg.raw_x = rx;
  dbg.raw_y = ry;
  if (!touch_to_screen(rx, ry, &x, &y)) return;
  dbg.scr_x = x;
  dbg.scr_y = y;
  lcd_fill(x ? (uint16_t)(x - 1) : 0, y ? (uint16_t)(y - 1) : 0, 3, 3, LCD_GREEN);
}

/* ---- khoi tao va vong lap ---- */

void test_init(void)
{
  relay_init();                      /* lam dau tien: nha ca 3 relay */
  dbg.lcd_id = lcd_init();
  touch_init();
  if (touch_pressed()) calibrate();
  screen_clear();
  dbg.rc522_ver = rc522_init();
}

static void handle_key3x4(char k)
{
  dbg.key3x4 = k;
  if (k == '1')      relay_light_toggle(1);
  else if (k == '2') relay_light_toggle(2);
  else if (k == '3') relay_lock_pulse();
  else if (k == '*') screen_clear();
}

void test_run(void)
{
  static uint32_t t_card, t_slow;

  relay_task();
  mq_task();
  shtc3_task();

  char k = keypad_task();
  if (k) handle_key3x4(k);

  uint8_t b = keys16_task();
  if (b) dbg.key16 = b;

  if (HAL_GetTick() - t_card >= 100) {
    t_card = HAL_GetTick();
    uint8_t uid[10];
    uint8_t n = rc522_read_uid(uid);
    if (n) {
      for (int i = 0; i < 10; i++) dbg.uid[i] = (i < n) ? uid[i] : 0;
      dbg.uid_len = n;
      dbg.card_count++;
    }
  }

  if (HAL_GetTick() - t_slow >= 500) {
    t_slow = HAL_GetTick();
    HAL_GPIO_TogglePin(LED_DEBUG_GPIO_Port, LED_DEBUG_Pin);   /* nhip tim */
    dbg.rc522_ver = rc522_version();
    if (dbg.rc522_ver == 0x00 || dbg.rc522_ver == 0xFF) rc522_init();
  }

  dbg.gas_mq2     = mq_gas();
  dbg.smoke_mq135 = mq_smoke();
  dbg.temp_x10    = shtc3.temp_x10;
  dbg.humi_x10    = shtc3.humi_x10;
  dbg.sht_ok      = shtc3.ok_count;
  dbg.sht_err     = shtc3.err_count;
  dbg.light1      = relay_light_get(1);
  dbg.light2      = relay_light_get(2);
  dbg.lock        = relay_lock_is_on();

  touch_task();
  screen_task();
}
