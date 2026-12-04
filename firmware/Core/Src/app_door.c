#include <stdio.h>
#include <string.h>
#include "app_door.h"
#include "app_ui.h"
#include "drv_relay.h"
#include "drv_buzzer.h"
#include "drv_store.h"
#include "link_esp.h"

#define ENTRY_TIMEOUT_MS  10000u      /* DOOR-02 */
#define MAX_FAILS         5           /* DOOR-05 */
#define LOCKOUT_MS        60000u

static char     pin[PIN_MAX + 1];
static uint8_t  pin_len;
static uint8_t  entering, fails, locked;
static uint32_t t_key, t_lock;
static uint8_t  app_fails, app_locked;
static uint32_t t_app_lock;

/* Ghi nhat ky va bao len app */
static void note(evt_t type, src_t src)
{
  store_log(type, src);
  link_event(type, src);
}

static void entry_end(void)
{
  entering = 0;
  pin_len = 0;
  memset(pin, 0, sizeof pin);
}

static door_res_t open_door(src_t src, const char *what)
{
  if (relay_lock_pulse()) {
    buzzer_ok();
    ui_toast(what, UI_GOOD);
    note(EVT_OPEN, src);
  } else if (!relay_lock_is_on()) {              /* dang nghi giua hai xung (DOOR-04) */
    buzzer_error();
    ui_toast("Chot dang nghi, thu lai", UI_WARN);
    return DOOR_BUSY;
  }
  return DOOR_OK;
}

static void submit(void)
{
  if (pin_len == 0) {                            /* "*#": huy */
    entry_end();
    return;
  }
  if (!store_ok() || store_pin_is_default()) {
    buzzer_error();
    ui_toast(store_ok() ? "Chua doi ma mac dinh" : "Loi EEPROM", UI_WARN);
    entry_end();
    return;
  }

  uint8_t ok = store_pin_check(pin);
  entry_end();

  if (ok) {
    fails = 0;
    open_door(SRC_CODE, "MO CUA: dung ma");
  } else if (++fails >= MAX_FAILS) {
    fails = 0;
    locked = 1;
    t_lock = HAL_GetTick();
    buzzer_lockout();
    ui_toast("Sai 5 lan: khoa 60 giay", UI_BAD);
    note(EVT_PINLOCK, SRC_NONE);
  } else {
    char s[24];
    snprintf(s, sizeof s, "Sai ma (%u/%u)", fails, MAX_FAILS);
    buzzer_error();
    ui_toast(s, UI_BAD);
  }
}

void door_key(char k)
{
  if (door_lockout_s()) {
    if (!buzzer_busy()) buzzer_beep(500, 100, 0, 1);
    return;
  }

  if (!entering) {                               /* phai bam * truoc */
    if (k == '*') {
      entering = 1;
      pin_len = 0;
      t_key = HAL_GetTick();
      buzzer_beep(2000, 120, 0, 1);
    } else {
      ui_toast("Bam * de nhap ma", UI_INFO);
    }
    return;
  }

  t_key = HAL_GetTick();
  if (k >= '0' && k <= '9') {
    if (pin_len < PIN_MAX) {
      pin[pin_len++] = k;
      buzzer_key();
    } else {
      buzzer_beep(500, 100, 0, 1);
    }
  } else if (k == '*') {                         /* xoa; dang trong thi thoat */
    buzzer_key();
    if (pin_len) {
      pin_len = 0;
      memset(pin, 0, sizeof pin);
    } else {
      entry_end();
    }
  } else if (k == '#') {
    submit();
  }
}

void door_card(const uint8_t *uid, uint8_t len)
{
  if (store_card_known(uid, len)) {
    open_door(SRC_CARD, "MO CUA: the");
  } else {
    char s[32];
    int n = snprintf(s, sizeof s, "The la ");
    for (int i = 0; i < len && n + 2 < (int)sizeof s; i++) n += snprintf(s + n, sizeof s - n, "%02X", uid[i]);
    buzzer_error();                              /* DOOR-06 */
    ui_toast(s, UI_BAD);
    note(EVT_CARD, SRC_NONE);
  }
}

void door_inside_open(void)
{
  open_door(SRC_KEY, "MO CUA: tu trong");
}

static uint8_t app_code_ok(const char *code)
{
  if (app_locked) {
    if (HAL_GetTick() - t_app_lock < LOCKOUT_MS) return 0;
    app_locked = 0;
  }
  if (store_pin_check(code)) {
    app_fails = 0;
    return 1;
  }
  if (++app_fails >= MAX_FAILS) {
    app_fails = 0;
    app_locked = 1;
    t_app_lock = HAL_GetTick();
    ui_toast("App sai 5 lan: khoa 60s", UI_BAD);
    note(EVT_PINLOCK, SRC_APP);
  }
  return 0;
}

door_res_t door_app_unlock(const char *code)
{
  if (!store_ok() || store_pin_is_default() || !app_code_ok(code)) return DOOR_ERR;
  return open_door(SRC_APP, "MO CUA: tu app");
}

door_res_t door_app_setpin(const char *old_code, const char *new_code)
{
  if (!store_ok() || !app_code_ok(old_code)) return DOOR_ERR;

  size_t n = strlen(new_code);
  if (n < PIN_MIN || n > PIN_MAX || strspn(new_code, "0123456789") != n || !strcmp(new_code, PIN_DEFAULT))
    return DOOR_ERR;
  if (store_pin_set(new_code) != STORE_OK) return DOOR_ERR;

  ui_toast("App vua doi ma cua", UI_WARN);
  return DOOR_OK;
}

void door_task(void)
{
  if (entering && HAL_GetTick() - t_key >= ENTRY_TIMEOUT_MS) {
    entry_end();
    ui_toast("Het gio nhap ma", UI_WARN);
  }
  if (locked && HAL_GetTick() - t_lock >= LOCKOUT_MS) locked = 0;
}

int8_t door_entry_len(void)
{
  return entering ? (int8_t)pin_len : -1;
}

uint8_t door_lockout_s(void)
{
  if (!locked) return 0;
  uint32_t e = HAL_GetTick() - t_lock;
  return e >= LOCKOUT_MS ? 0 : (uint8_t)((LOCKOUT_MS - e + 999u) / 1000u);
}
