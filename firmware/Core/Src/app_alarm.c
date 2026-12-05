#include "app_alarm.h"
#include "app_ui.h"
#include "drv_buzzer.h"
#include "drv_mq.h"
#include "drv_relay.h"
#include "drv_shtc3.h"
#include "drv_store.h"
#include "link_esp.h"

#define TEMP_WARN_X10     450
#define TEMP_FIRE_X10     570
#define TEMP_CLEAR_X10    550
#define GAS_WARN_LVL      120u
#define GAS_ALARM_LVL     200u
#define GAS_CLEAR_LVL     185u
#define SMOKE_WARN_LVL    120u
#define SMOKE_ALARM_LVL   200u
#define SMOKE_CLEAR_LVL   185u
#define BOOT_GRACE_MS     8000u
#define SAFE_HOLD_MS      2000u
#define SIREN_PERIOD_MS   1400u
#define SUPPRESS_MS       (30u * 60u * 1000u)

static alarm_state_t cur_state = ALARM_SAFE;
static uint8_t       muted;
static uint8_t       escape_done;
static uint8_t       suppressed;
static uint8_t       siren_active;
static uint32_t      t_boot;
static uint32_t      t_safe_hold;
static uint32_t      t_siren;
static uint32_t      t_suppress;

void alarm_init(void)
{
  cur_state = ALARM_SAFE;
  muted = 0;
  escape_done = 0;
  suppressed = 0;
  siren_active = 0;
  t_boot = HAL_GetTick();
  t_safe_hold = 0;
  t_siren = 0;
  t_suppress = 0;
}

void alarm_mute(void)
{
  if (cur_state == ALARM_FIRE || cur_state == ALARM_GAS) muted = 1;
  siren_active = 0;
  buzzer_off();
}

void alarm_suppress_30m(void)
{
  suppressed = 1;
  t_suppress = HAL_GetTick();
  cur_state = ALARM_SAFE;
  muted = 0;
  escape_done = 0;
  siren_active = 0;
  t_safe_hold = 0;
  buzzer_off();
  store_log(EVT_SAFE, SRC_APP);
  ui_toast("An toan: tat bao 30p", UI_GOOD);
}

uint16_t alarm_suppress_s(void)
{
  if (!suppressed) return 0;
  uint32_t e = HAL_GetTick() - t_suppress;
  if (e >= SUPPRESS_MS) return 0;
  return (uint16_t)((SUPPRESS_MS - e + 999u) / 1000u);
}

alarm_state_t alarm_state(void)
{
  return cur_state;
}

uint8_t alarm_is_muted(void)
{
  return muted;
}

void alarm_task(void)
{
  uint32_t now = HAL_GetTick();

  if (suppressed) {
    if (now - t_suppress >= SUPPRESS_MS) {
      suppressed = 0;
    } else {
      cur_state = ALARM_SAFE;
      muted = 0;
      t_safe_hold = 0;
      return;
    }
  }

  uint8_t sht_ok = link_sht_ok();
  uint8_t mq_ready = (link_warmup_s() == 0);
  uint16_t gas = mq_ready ? link_gas_level() : 0u;
  uint16_t smoke = mq_ready ? link_smoke_level() : 0u;
  int16_t temp_x10 = sht_ok ? shtc3.temp_x10 : 0;

  uint8_t fire_cond = (sht_ok && temp_x10 >= TEMP_FIRE_X10) || (mq_ready && smoke >= SMOKE_ALARM_LVL);
  uint8_t gas_cond = (mq_ready && gas >= GAS_ALARM_LVL);
  uint8_t warn_cond = (sht_ok && temp_x10 >= TEMP_WARN_X10) ||
                      (mq_ready && (gas >= GAS_WARN_LVL || smoke >= SMOKE_WARN_LVL));
  uint8_t fault_cond = (!sht_ok && (now - t_boot >= BOOT_GRACE_MS));

  if (fire_cond) {
    t_safe_hold = 0;
    if (cur_state != ALARM_FIRE) {
      cur_state = ALARM_FIRE;
      muted = 0;
      t_siren = 0;
      store_log(EVT_FIRE, SRC_NONE);
      link_event(EVT_FIRE, SRC_NONE);
      ui_toast("BAO CHAY! Khan cap!", UI_BAD);
    }
    if (!escape_done && mq_ready && smoke >= SMOKE_ALARM_LVL && sht_ok && temp_x10 >= TEMP_WARN_X10) {
      if (relay_lock_pulse()) {
        escape_done = 1;
        store_log(EVT_OPEN, SRC_FIRE);
        link_event(EVT_OPEN, SRC_FIRE);
        ui_toast("MO CUA THOAT HIEM!", UI_BAD);
      }
    }
  } else if (gas_cond) {
    t_safe_hold = 0;
    if (cur_state != ALARM_FIRE && cur_state != ALARM_GAS) {
      cur_state = ALARM_GAS;
      muted = 0;
      t_siren = 0;
      store_log(EVT_GAS, SRC_NONE);
      link_event(EVT_GAS, SRC_NONE);
      ui_toast("RO RI KHI GAS!", UI_BAD);
    }
  } else if (cur_state == ALARM_FIRE || cur_state == ALARM_GAS) {
    if (siren_active) {
      siren_active = 0;
      buzzer_off();                                  /* het chay/gas: tat coi ngay lap tuc */
    }
    uint8_t below_clear = (!sht_ok || temp_x10 < TEMP_CLEAR_X10) &&
                          (!mq_ready || (gas < GAS_CLEAR_LVL && smoke < SMOKE_CLEAR_LVL));
    if (below_clear) {
      if (!t_safe_hold) t_safe_hold = now;
      else if (now - t_safe_hold >= SAFE_HOLD_MS) {
        cur_state = fault_cond ? ALARM_FAULT : (warn_cond ? ALARM_WARN : ALARM_SAFE);
        muted = 0;
        escape_done = 0;
        t_safe_hold = 0;
        buzzer_off();
        store_log(EVT_SAFE, SRC_NONE);
        link_event(EVT_SAFE, SRC_NONE);
        ui_toast("He thong AN TOAN", UI_GOOD);
      }
    } else {
      t_safe_hold = 0;
    }
  } else if (fault_cond) {
    if (siren_active) {
      siren_active = 0;
      buzzer_off();
    }
    if (cur_state != ALARM_FAULT) {
      cur_state = ALARM_FAULT;
      store_log(EVT_FAULT, SRC_NONE);
      link_event(EVT_FAULT, SRC_NONE);
      ui_toast("Loi cam bien SHTC3", UI_WARN);
    }
  } else {
    if (siren_active) {
      siren_active = 0;
      buzzer_off();
    }
    if (cur_state == ALARM_FAULT) {
      link_event(EVT_SAFE, SRC_NONE);
      ui_toast("Cam bien da phuc hoi", UI_GOOD);
    }
    cur_state = warn_cond ? ALARM_WARN : ALARM_SAFE;
  }

  if (((cur_state == ALARM_FIRE && fire_cond) || (cur_state == ALARM_GAS && gas_cond)) && !muted) {
    siren_active = 1;
    if (!buzzer_busy() && (t_siren == 0 || now - t_siren >= SIREN_PERIOD_MS)) {
      t_siren = now;
      buzzer_beep(cur_state == ALARM_FIRE ? 2600u : 2000u, 300u, 150u, 2u);
    }
  } else if (siren_active) {
    siren_active = 0;
    buzzer_off();
  }
}
