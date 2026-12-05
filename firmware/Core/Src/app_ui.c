/* LCD 240x320 = 20 dong x 30 cot (chu 8x16). Moi 100 ms dung lai noi dung mong muon,
   moi vong lap chi ve 1 dong, va chi ve cac ky tu da doi, de khong giu vong lap lau. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "app_ui.h"
#include "app_alarm.h"
#include "app_door.h"
#include "drv_lcd.h"
#include "drv_keys16.h"
#include "drv_relay.h"
#include "drv_buzzer.h"
#include "drv_store.h"
#include "drv_rtc.h"
#include "drv_mq.h"
#include "drv_rc522.h"
#include "drv_shtc3.h"
#include "link_esp.h"

#define ROWS             20
#define COLS             30
#define TOAST_ROW        15
#define TOAST_MS         3000u
#define MENU_TIMEOUT_MS  20000u        /* UI-05 */
#define CARD_WAIT_MS     10000u        /* UI-04 */

typedef enum { SCR_MAIN, SCR_PIN, SCR_MENU, SCR_NEW1, SCR_NEW2, SCR_ADD, SCR_DEL, SCR_CLEAR } screen_t;

typedef struct {
  char     text[COLS + 1];
  uint8_t  scale;              /* 1 hoac 2; 0 = bi dong chu to phia tren che */
  uint16_t color;
} row_t;

static row_t    want[ROWS], shown[ROWS];
static screen_t scr;
static uint8_t  cursor;                         /* muc menu dang chon */
static char     entry[PIN_MAX + 1], first[PIN_MAX + 1];
static char     cur_code[PIN_MAX + 1];          /* ma hien tai, chi giu khi dang o trong menu */
static uint8_t  entry_len;
static uint32_t t_key, t_wait;

static char     toast[COLS + 1];
static uint16_t toast_color;
static uint32_t t_toast;

static rtc_time_t clk;
static uint8_t    clk_ok, rc_ok = 1;
static uint32_t   t_clk, sht_seen, t_sht;
static uint16_t   gas, smoke, gas_lvl, smoke_lvl; /* so hien thi, lam moi 2 lan/giay */

/* ---- dung noi dung ---- */

static void put(uint8_t r, uint8_t scale, uint16_t color, const char *fmt, ...)
{
  char s[48];
  va_list ap;

  va_start(ap, fmt);
  vsnprintf(s, sizeof s, fmt, ap);
  va_end(ap);

  snprintf(want[r].text, sizeof want[r].text, "%-*.*s", COLS / scale, COLS / scale, s);
  want[r].scale = scale;
  want[r].color = color;
  if (scale == 2 && r + 1 < ROWS) memset(&want[r + 1], 0, sizeof want[r + 1]);
}

static const char *stars(uint8_t n)
{
  static char s[PIN_MAX + 1];

  if (n > PIN_MAX) n = PIN_MAX;
  memset(s, '*', n);
  s[n] = 0;
  return s;
}

static void build_main(void)
{
  uint8_t locked = door_lockout_s();
  int8_t  typed = door_entry_len();

  if (clk_ok) {
    put(0, 1, LCD_YELLOW, "NHA THONG MINH    %02u:%02u:%02u", clk.hour, clk.min, clk.sec);
    put(1, 1, LCD_WHITE, "%20s%02u/%02u/20%02u", "", clk.day, clk.month, clk.year);
  } else {
    put(0, 1, LCD_YELLOW, "NHA THONG MINH    --:--:--");
  }

  if (sht_seen && HAL_GetTick() - t_sht < 7000u) {
    put(2, 2, LCD_WHITE, "Nhiet %3d.%d C", shtc3.temp_x10 / 10, shtc3.temp_x10 % 10);
    put(4, 2, LCD_WHITE, "Do am %3d.%d %%", shtc3.humi_x10 / 10, shtc3.humi_x10 % 10);
  } else {
    put(2, 2, LCD_WHITE, "Nhiet    --");
    put(4, 2, LCD_WHITE, "Do am    --");
  }
  if (link_warmup_s()) {                        /* cung quy uoc voi so gui len app */
    put(6, 2, LCD_CYAN, "Gas         --");
    put(8, 2, LCD_CYAN, "Khoi        --");
  } else {
    put(6, 2, LCD_CYAN, "Gas    %3u/500", gas_lvl);
    put(8, 2, LCD_CYAN, "Khoi   %3u/500", smoke_lvl);
  }

  put(11, 1, LCD_WHITE, "Den 1: %s       Den 2: %s",
      relay_light_get(1) ? "BAT" : "TAT", relay_light_get(2) ? "BAT" : "TAT");
  put(12, 1, relay_lock_is_on() ? LCD_GREEN : LCD_WHITE, "Cua  : %s      Wi-Fi: %s",
      relay_lock_is_on() ? "MO  " : "DONG", link_wifi_ok() ? "OK" : "--");

  if (locked) {
    put(14, 1, LCD_RED, "Ban phim 3x4 bi khoa: %u s", locked);
  } else if (typed >= 0) {
    put(13, 1, LCD_CYAN, "(# xac nhan, * xoa)");
    put(14, 1, LCD_CYAN, "Nhap ma cua: %s", stars((uint8_t)typed));
  } else if (alarm_state() == ALARM_FIRE) {
    put(14, 1, LCD_RED, alarm_is_muted() ? "BAO CHAY! Bam B bat coi" : "BAO CHAY! Bam B tat coi");
  } else if (alarm_state() == ALARM_GAS) {
    put(14, 1, LCD_RED, alarm_is_muted() ? "RO RI GAS! Bam B bat coi" : "RO RI GAS! Bam B tat coi");
  } else if (alarm_state() == ALARM_WARN) {
    put(14, 1, LCD_YELLOW, "CANH BAO: Nhiet/Gas/Khoi cao");
  } else if (!store_ok()) {
    put(14, 1, LCD_RED, "LOI EEPROM!");
  } else if (!rc_ok) {
    put(14, 1, LCD_RED, "LOI dau doc the RC522!");
  } else if (alarm_state() == ALARM_FAULT) {
    put(14, 1, LCD_RED, "LOI cam bien SHTC3!");
  } else if (link_pin_unsynced()) {
    put(14, 1, LCD_YELLOW, "Ma kit KHAC ma tren app!");
  } else if (link_warmup_s() > 0) {
    put(14, 1, LCD_YELLOW, "MQ dang lam nong: %u s", link_warmup_s());
  } else if (store_pin_is_default()) {
    put(14, 1, LCD_YELLOW, "Chua doi ma: bam > de doi");
  }

  put(18, 1, LCD_CYAN, "^ den 1   v den 2   > menu");
  put(19, 1, LCD_CYAN, "< mo cua     B tat/bat coi");
}

static void build_menu(void)
{
  static const char * const item[4] = { "Doi ma cua", "Them the", "Xoa the", "Xoa het the" };

  put(1, 2, LCD_YELLOW, "MENU");
  for (uint8_t i = 0; i < 4; i++) {
    put((uint8_t)(4 + 2 * i), 1, i == cursor ? LCD_GREEN : LCD_WHITE, "%c %u. %s",
        i == cursor ? '>' : ' ', i + 1, item[i]);
  }
  put(12, 1, LCD_WHITE, "The da luu: %u/%u", store_card_count(), CARD_SLOTS);
  put(14, 1, LCD_CYAN, "ADC: gas %u  khoi %u", gas, smoke);   /* so tho de can nguong */
  put(18, 1, LCD_CYAN, "^ v: chon      E: dong y");
  put(19, 1, LCD_CYAN, "B: thoat       < mo cua");
}

static void build(void)
{
  for (uint8_t r = 0; r < ROWS; r++) put(r, 1, LCD_WHITE, "");

  switch (scr) {
  case SCR_MAIN:
    build_main();
    break;
  case SCR_MENU:
    build_menu();
    break;
  case SCR_PIN:
  case SCR_NEW1:
  case SCR_NEW2:
    put(1, 2, LCD_YELLOW, scr == SCR_PIN ? "VAO MENU" : scr == SCR_NEW1 ? "MA MOI" : "NHAP LAI");
    put(4, 1, LCD_WHITE, scr == SCR_PIN ? "Nhap ma cua hien tai:" :
                         scr == SCR_NEW1 ? "Ma moi (4-6 so):" : "Go lai ma moi:");
    put(6, 2, LCD_WHITE, "%s_", stars(entry_len));
    if (scr != SCR_PIN && store_pin_is_default()) put(9, 1, LCD_YELLOW, "Phai doi ma mac dinh");
    put(18, 1, LCD_CYAN, "E: xong        B: xoa/huy");
    put(19, 1, LCD_CYAN, "< mo cua");
    break;
  case SCR_ADD:
  case SCR_DEL: {
    uint32_t used = HAL_GetTick() - t_wait;
    put(1, 2, LCD_YELLOW, scr == SCR_ADD ? "THEM THE" : "XOA THE");
    put(5, 1, LCD_WHITE, "Dua the vao dau doc...");
    put(7, 1, LCD_WHITE, "Con %lu giay",
        (unsigned long)(used >= CARD_WAIT_MS ? 0 : (CARD_WAIT_MS - used + 999u) / 1000u));
    put(19, 1, LCD_CYAN, "B: huy         < mo cua");
    break;
  }
  case SCR_CLEAR:
    put(1, 2, LCD_RED, "XOA HET?");
    put(5, 1, LCD_WHITE, "Dang luu %u the", store_card_count());
    put(18, 1, LCD_CYAN, "E: dong y      B: khong");
    put(19, 1, LCD_CYAN, "< mo cua");
    break;
  }

  if (toast[0] && HAL_GetTick() - t_toast < TOAST_MS) put(TOAST_ROW, 1, toast_color, "%s", toast);
}

/* Ve toi da 1 dong da thay doi */
static void render_one(void)
{
  static uint8_t next;

  for (uint8_t i = 0; i < ROWS; i++) {
    uint8_t r = (uint8_t)((next + i) % ROWS);
    if (memcmp(&want[r], &shown[r], sizeof want[r]) == 0) continue;

    row_t old = shown[r];
    shown[r] = want[r];
    uint8_t scale = want[r].scale;
    if (scale == 0) continue;                               /* dong bi che: khong ve */

    if (r > 0 && shown[r - 1].scale == 2) shown[r - 1].scale = 0xFF;   /* bi ve de: ve lai sau */
    if (scale == 2 && r + 1 < ROWS) shown[r + 1] = want[r + 1];

    /* cung co chu, cung mau: chi ve doan ky tu khac nhau */
    uint8_t from = 0, to = (uint8_t)(COLS / scale);
    if (old.scale == scale && old.color == want[r].color) {
      while (from < to && old.text[from] == want[r].text[from]) from++;
      while (to > from && old.text[to - 1] == want[r].text[to - 1]) to--;
    }
    char part[COLS + 1];
    memcpy(part, want[r].text + from, (size_t)(to - from));
    part[to - from] = 0;
    lcd_text((uint16_t)(from * 8 * scale), (uint16_t)(r * 16), part, want[r].color, LCD_BLACK, scale);
    next = (uint8_t)((r + 1) % ROWS);
    return;
  }
}

/* ---- phim va the ---- */

static void go(screen_t s)
{
  scr = s;
  entry_len = 0;
  memset(entry, 0, sizeof entry);
  if (s == SCR_MAIN) memset(cur_code, 0, sizeof cur_code);
  t_key = HAL_GetTick();
  if (s == SCR_ADD || s == SCR_DEL) t_wait = t_key;
}

static void fail(const char *msg)
{
  buzzer_error();
  ui_toast(msg, UI_BAD);
}

static void done(const char *msg)
{
  buzzer_ok();
  ui_toast(msg, UI_GOOD);
}

static void confirm_pin(void)
{
  if (scr == SCR_PIN) {
    if (!store_pin_check(entry)) {
      fail("Sai ma");
      go(SCR_MAIN);
    } else if (store_pin_is_default()) {
      memcpy(cur_code, entry, sizeof cur_code);
      buzzer_ok();
      go(SCR_NEW1);                          /* bat buoc doi ma mac dinh */
    } else {
      memcpy(cur_code, entry, sizeof cur_code);
      buzzer_key();
      go(SCR_MENU);
    }
    return;
  }

  if (entry_len < PIN_MIN) {
    fail("Ma phai 4-6 so");
    return;
  }
  if (scr == SCR_NEW1) {
    if (strcmp(entry, PIN_DEFAULT) == 0) {
      fail("Chon ma khac 1234");
      go(SCR_NEW1);
      return;
    }
    memcpy(first, entry, sizeof first);
    buzzer_key();
    go(SCR_NEW2);
    return;
  }

  if (strcmp(entry, first) != 0) {           /* UI-03: hai lan phai trung */
    fail("Hai lan khong khop");
    go(SCR_NEW1);
  } else if (store_pin_set(entry) == STORE_OK) {
    done("Da doi ma");
    link_pin_changed(cur_code, entry);       /* bao ma moi len app */
    memcpy(cur_code, entry, sizeof cur_code);
    go(SCR_MENU);
  } else {
    fail("Loi ghi EEPROM");
    go(SCR_MENU);
  }
  memset(first, 0, sizeof first);
}

static void edit_pin(char k)
{
  if (k >= '0' && k <= '9') {
    if (entry_len < PIN_MAX) {
      entry[entry_len++] = k;
      buzzer_key();
    }
  } else if (k == KEY16_BACK) {
    buzzer_key();
    if (entry_len) entry[--entry_len] = 0;
    else go(scr == SCR_PIN || store_pin_is_default() ? SCR_MAIN : SCR_MENU);
  } else if (k == KEY16_ENTER) {
    confirm_pin();
  }
}

static void select_item(void)
{
  uint8_t cards = store_card_count();

  if (cursor == 0) {
    go(SCR_NEW1);
  } else if (cursor == 1) {
    if (cards >= CARD_SLOTS) fail("Da day 20 the");
    else go(SCR_ADD);
  } else if (!cards) {
    fail("Chua co the nao");
  } else {
    go(cursor == 2 ? SCR_DEL : SCR_CLEAR);
  }
}

void ui_key(char k)
{
  if (k == KEY16_LEFT) {                     /* DOOR-07: o man hinh nao cung mo duoc */
    door_inside_open();
    return;
  }
  t_key = HAL_GetTick();

  switch (scr) {
  case SCR_MAIN:
    if (k == KEY16_UP) {
      relay_light_toggle(1);
      buzzer_key();
    } else if (k == KEY16_DOWN) {
      relay_light_toggle(2);
      buzzer_key();
    } else if (k == KEY16_RIGHT) {
      if (!store_ok()) {
        fail("Loi EEPROM");
      } else {
        buzzer_key();
        cursor = 0;
        go(SCR_PIN);
      }
    } else if (k == KEY16_BACK) {
      uint8_t r = alarm_toggle_mute();
      if (r) ui_toast(r == 1 ? "Da tat coi (B: bat lai)" : "Da bat lai coi", r == 1 ? UI_WARN : UI_GOOD);
    }
    break;

  case SCR_PIN:
  case SCR_NEW1:
  case SCR_NEW2:
    edit_pin(k);
    break;

  case SCR_MENU:
    buzzer_key();
    if (k == KEY16_UP) cursor = (uint8_t)((cursor + 3) % 4);
    else if (k == KEY16_DOWN) cursor = (uint8_t)((cursor + 1) % 4);
    else if (k >= '1' && k <= '4') { cursor = (uint8_t)(k - '1'); select_item(); }
    else if (k == KEY16_ENTER) select_item();
    else if (k == KEY16_BACK) go(SCR_MAIN);
    break;

  case SCR_ADD:
  case SCR_DEL:
    if (k == KEY16_BACK) {
      buzzer_key();
      go(SCR_MENU);
    }
    break;

  case SCR_CLEAR:
    if (k == KEY16_ENTER) {
      if (store_card_clear() == STORE_OK) done("Da xoa het the");
      else fail("Loi ghi EEPROM");
      go(SCR_MENU);
    } else if (k == KEY16_BACK) {
      buzzer_key();
      go(SCR_MENU);
    }
    break;
  }
}

uint8_t ui_wants_card(void)
{
  return scr == SCR_ADD || scr == SCR_DEL;
}

void ui_card(const uint8_t *uid, uint8_t len)
{
  if (scr == SCR_ADD) {
    switch (store_card_add(uid, len)) {
    case STORE_OK:     done("Da them the"); break;
    case STORE_EXISTS: fail("The nay da co"); break;
    case STORE_FULL:   fail("Da day 20 the"); break;
    default:           fail("Loi ghi EEPROM"); break;
    }
  } else if (scr == SCR_DEL) {
    switch (store_card_remove(uid, len)) {
    case STORE_OK:        done("Da xoa the"); break;
    case STORE_NOT_FOUND: fail("The khong co trong ds"); break;
    default:              fail("Loi ghi EEPROM"); break;
    }
  } else {
    return;
  }
  go(SCR_MENU);
}

void ui_toast(const char *msg, ui_level_t level)
{
  static const uint16_t color[] = { LCD_WHITE, LCD_GREEN, LCD_YELLOW, LCD_RED };

  snprintf(toast, sizeof toast, "%s", msg);
  toast_color = color[level];
  t_toast = HAL_GetTick();
}

void ui_init(void)
{
  lcd_clear(LCD_BLACK);
  memset(shown, 0, sizeof shown);
  go(SCR_MAIN);
  build();
}

void ui_task(void)
{
  static uint32_t t_build;
  static alarm_state_t seen = ALARM_SAFE;
  uint32_t now = HAL_GetTick();

  if (alarm_state() != seen) {                   /* UI-06: bao dong chiem man hinh */
    seen = alarm_state();
    if ((seen == ALARM_GAS || seen == ALARM_FIRE) && scr != SCR_MAIN) go(SCR_MAIN);
  }

  if (scr == SCR_ADD || scr == SCR_DEL) {
    if (now - t_wait >= CARD_WAIT_MS) {
      fail("Het gio cho the");
      go(SCR_MENU);
    }
  } else if (scr != SCR_MAIN && now - t_key >= MENU_TIMEOUT_MS) {
    go(SCR_MAIN);
  }

  if (shtc3.ok_count != sht_seen) {
    sht_seen = shtc3.ok_count;
    t_sht = now;
  }

  if (now - t_build >= 100u) {
    t_build = now;
    if (now - t_clk >= 500u) {
      t_clk = now;
      clk_ok = rtc_read(&clk);
      uint8_t v = rc522_version();
      rc_ok = v != 0x00 && v != 0xFF;
      gas = mq_gas();
      smoke = mq_smoke();
      gas_lvl = link_gas_level();
      smoke_lvl = link_smoke_level();
    }
    build();
  }
  render_one();
}
