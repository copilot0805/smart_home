/* Bao dong theo dac ta. STM32 tu quyet, khong can mang.
     Canh bao : gas/khoi >= 120 hoac nhiet >= 45 C    -> bip ngat quang; het khi duoi nguong 10 s
     Bao gas  : gas  >= 200 trong 5 s                 -> coi; het khi gas < 120 trong 30 s
     Bao chay : khoi >= 200 trong 10 s, hoac >= 57 C  -> coi; het khi khoi va nhiet ha xuong trong 30 s
   Tat coi (phim B hoac app) khong xoa bao dong va khong bao gio tat viec phat hien. */
#include "app_alarm.h"
#include "app_ui.h"
#include "drv_buzzer.h"
#include "drv_relay.h"
#include "drv_shtc3.h"
#include "drv_store.h"
#include "link_esp.h"

#define TEMP_WARN_X10     450
#define TEMP_FIRE_X10     570
#define TEMP_CLEAR_X10    550
#define WARN_LVL          120u
#define ALARM_LVL         200u
#define HOLD_LVL          185u       /* da vuot 200 thi chi dem lai tu dau khi tut duoi muc nay */

#define WARN_ON_MS        1000u
#define WARN_OFF_MS       10000u
#define GAS_ON_MS         5000u
#define SMOKE_ON_MS       10000u
#define CLEAR_MS          30000u
#define BOOT_GRACE_MS     8000u
#define SIREN_PERIOD_MS   1400u
#define BEEP_PERIOD_MS    3000u

typedef struct { uint32_t t0; uint8_t run; } hold_t;

static alarm_state_t cur_state = ALARM_SAFE;
static uint8_t       muted;
static uint8_t       escape_done;
static uint8_t       siren_active;
static uint32_t      t_boot, t_sound;
static hold_t        h_warn, h_gas, h_smoke, h_clear;

/* 1 khi dieu kien giu duoc du ms: "start" bat dau dem, mat "keep" thi dem lai */
static uint8_t held(hold_t *h, uint8_t start, uint8_t keep, uint32_t ms)
{
  uint32_t now = HAL_GetTick();

  if (!h->run) {
    if (start) { h->run = 1; h->t0 = now; }
  } else if (!keep) {
    h->run = 0;
  }
  return h->run && now - h->t0 >= ms;
}

static void silence(void)
{
  if (siren_active) {
    siren_active = 0;
    buzzer_off();
  }
}

void alarm_init(void)
{
  cur_state = ALARM_SAFE;
  muted = 0;
  escape_done = 0;
  siren_active = 0;
  t_boot = HAL_GetTick();
  t_sound = 0;
  h_warn.run = h_gas.run = h_smoke.run = h_clear.run = 0;
}

static uint8_t sounding_state(void)
{
  return cur_state == ALARM_WARN || cur_state == ALARM_GAS || cur_state == ALARM_FIRE;
}

void alarm_mute(void)
{
  if (!sounding_state()) return;
  muted = 1;
  silence();
  buzzer_off();
}

void alarm_unmute(void)
{
  muted = 0;
  t_sound = 0;                                       /* keu lai ngay */
}

uint8_t alarm_toggle_mute(void)
{
  if (!sounding_state()) return 0;
  if (muted) {
    alarm_unmute();
    return 2;
  }
  alarm_mute();
  return 1;
}

alarm_state_t alarm_state(void)
{
  return cur_state;
}

uint8_t alarm_is_muted(void)
{
  return muted;
}

/* Bat dau (hoac chuyen loai) bao dong */
static void enter(alarm_state_t s)
{
  evt_t e = s == ALARM_FIRE ? EVT_FIRE : EVT_GAS;

  cur_state = s;
  muted = 0;
  t_sound = 0;
  h_clear.run = h_warn.run = 0;
  store_log(e, SRC_NONE);
  link_event(e, SRC_NONE);
  ui_toast(s == ALARM_FIRE ? "BAO CHAY! Khan cap!" : "RO RI KHI GAS!", UI_BAD);
}

static void end_incident(uint8_t still_warn)
{
  silence();
  cur_state = still_warn ? ALARM_WARN : ALARM_SAFE;
  if (!still_warn) muted = 0;                        /* da tat coi thi canh bao con lai cung im */
  escape_done = 0;
  h_warn.run = h_gas.run = h_smoke.run = h_clear.run = 0;
  store_log(EVT_SAFE, SRC_NONE);
  link_event(EVT_SAFE, SRC_NONE);
  ui_toast(still_warn ? "Het bao dong, con canh bao" : "He thong AN TOAN", still_warn ? UI_WARN : UI_GOOD);
}

void alarm_task(void)
{
  uint32_t now = HAL_GetTick();

  uint8_t  sht_ok = link_sht_ok();
  uint8_t  mq_ready = (link_warmup_s() == 0);
  uint16_t gas = mq_ready ? link_gas_level() : 0u;
  uint16_t smoke = mq_ready ? link_smoke_level() : 0u;
  int16_t  temp_x10 = sht_ok ? shtc3.temp_x10 : 0;

  uint8_t gas_on = held(&h_gas, gas >= ALARM_LVL, gas >= HOLD_LVL, GAS_ON_MS);
  uint8_t smoke_on = held(&h_smoke, smoke >= ALARM_LVL, smoke >= HOLD_LVL, SMOKE_ON_MS);
  uint8_t fire_on = smoke_on || (sht_ok && temp_x10 >= TEMP_FIRE_X10);
  uint8_t warn_raw = (sht_ok && temp_x10 >= TEMP_WARN_X10) || gas >= WARN_LVL || smoke >= WARN_LVL;
  uint8_t fault = !sht_ok && (now - t_boot >= BOOT_GRACE_MS);

  if (fire_on && cur_state != ALARM_FIRE) enter(ALARM_FIRE);
  else if (gas_on && cur_state != ALARM_FIRE && cur_state != ALARM_GAS) enter(ALARM_GAS);

  if (cur_state == ALARM_FIRE) {
    if (!escape_done && smoke >= ALARM_LVL && sht_ok && temp_x10 >= TEMP_WARN_X10) {
      if (relay_lock_pulse()) {
        escape_done = 1;
        store_log(EVT_OPEN, SRC_FIRE);
        link_event(EVT_OPEN, SRC_FIRE);
        ui_toast("MO CUA THOAT HIEM!", UI_BAD);
      }
    }
    uint8_t quiet = smoke < HOLD_LVL && !(sht_ok && temp_x10 >= TEMP_CLEAR_X10);
    if (held(&h_clear, quiet, quiet, CLEAR_MS)) {
      if (gas >= ALARM_LVL) enter(ALARM_GAS);        /* het chay nhung van con gas */
      else end_incident(warn_raw);
    }
  } else if (cur_state == ALARM_GAS) {
    uint8_t quiet = gas < WARN_LVL;
    if (held(&h_clear, quiet, quiet, CLEAR_MS)) end_incident(warn_raw);
  } else if (cur_state == ALARM_WARN) {
    if (held(&h_clear, !warn_raw, !warn_raw, WARN_OFF_MS)) {
      cur_state = ALARM_SAFE;
      muted = 0;
      h_clear.run = 0;
    }
  } else if (held(&h_warn, warn_raw, warn_raw, WARN_ON_MS)) {
    cur_state = ALARM_WARN;
    muted = 0;
    t_sound = 0;
    h_warn.run = h_clear.run = 0;
  } else if (fault) {
    if (cur_state != ALARM_FAULT) {
      cur_state = ALARM_FAULT;
      store_log(EVT_FAULT, SRC_NONE);
      link_event(EVT_FAULT, SRC_NONE);
      ui_toast("Loi cam bien SHTC3", UI_WARN);
    }
  } else if (cur_state == ALARM_FAULT) {
    cur_state = ALARM_SAFE;
    link_event(EVT_SAFE, SRC_NONE);
    ui_toast("Cam bien da phuc hoi", UI_GOOD);
  }

  /* am thanh: coi suot thoi gian bao dong, bip thua khi chi canh bao */
  if (cur_state == ALARM_FIRE || cur_state == ALARM_GAS) {
    if (!muted && !buzzer_busy() && (t_sound == 0 || now - t_sound >= SIREN_PERIOD_MS)) {
      siren_active = 1;
      t_sound = now;
      buzzer_beep(cur_state == ALARM_FIRE ? 2600u : 2000u, 300u, 150u, 2u);
    }
  } else {
    silence();
    if (cur_state == ALARM_WARN && !muted && !buzzer_busy() &&
        (t_sound == 0 || now - t_sound >= BEEP_PERIOD_MS)) {
      t_sound = now;
      buzzer_beep(1500u, 80u, 0u, 1u);
    }
  }
}
