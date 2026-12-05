/* Chuong trinh chinh: vong lap khong chan, moi module tu giu nhip */
#include "app.h"
#include "main.h"
#include "app_alarm.h"
#include "app_door.h"
#include "app_ui.h"
#include "drv_relay.h"
#include "drv_buzzer.h"
#include "drv_keypad3x4.h"
#include "drv_keys16.h"
#include "drv_lcd.h"
#include "drv_mq.h"
#include "drv_rc522.h"
#include "drv_rtc.h"
#include "drv_shtc3.h"
#include "drv_store.h"
#include "link_esp.h"

/* DOOR-08: treo qua khoang 4 giay thi watchdog reset, relay tu nha */
static void watchdog_start(void)
{
  __HAL_DBGMCU_FREEZE_IWDG();          /* dung watchdog khi debugger dung CPU */
  IWDG->KR = 0xCCCC;                   /* chay (bat LSI ~32 kHz) */
  IWDG->KR = 0x5555;                   /* cho ghi PR, RLR */
  IWDG->PR = 4;                        /* chia 64 */
  IWDG->RLR = 2000;                    /* ~4 s */
  while (IWDG->SR) { }
  IWDG->KR = 0xAAAA;
}

void app_init(void)
{
  relay_init();                        /* lam dau tien: nha ca 3 relay */
  buzzer_init();
  lcd_init();
  lcd_text(0, 0, "Dang khoi dong...", LCD_WHITE, LCD_BLACK, 1);
  rtc_init();
  if (!store_init()) ui_toast("Loi EEPROM!", UI_BAD);
  rc522_init();
  alarm_init();
  ui_init();
  link_init();
  buzzer_beep(2000, 80, 0, 1);
  watchdog_start();
}

void app_run(void)
{
  static uint32_t t_card, t_led;

  IWDG->KR = 0xAAAA;
  relay_task();
  buzzer_task();
  mq_task();
  shtc3_task();
  alarm_task();
  link_task();

  char k = keypad_task();              /* ban phim 3x4 ngoai cua */
  if (k) door_key(k);

  uint8_t b = keys16_task();           /* 16 phim tren kit */
  if (b) ui_key(keys16_label(b));

  if (HAL_GetTick() - t_card >= 100) { /* DOOR-01 */
    t_card = HAL_GetTick();
    uint8_t uid[10];
    uint8_t n = rc522_read_uid(uid);
    if (n) {
      if (ui_wants_card()) ui_card(uid, n);
      else door_card(uid, n);
    }
  }

  door_task();
  ui_task();

  if (HAL_GetTick() - t_led >= 500) {  /* LED nhip tim */
    t_led = HAL_GetTick();
    HAL_GPIO_TogglePin(LED_DEBUG_GPIO_Port, LED_DEBUG_Pin);
  }
}
