/* Cau noi STM32 <-> ESP8266. STM32 quyet dinh moi thu; ESP chi chuyen tin va lenh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "link_esp.h"
#include "app_alarm.h"
#include "app_door.h"
#include "app_ui.h"
#include "drv_buzzer.h"
#include "drv_mq.h"
#include "drv_relay.h"
#include "drv_shtc3.h"

extern UART_HandleTypeDef huart2;

/* Moc quy doi ADC. BASE la mep tren cua dai nhieu khi sach, do tren kit ngay 03/12
   (MQ-2 622 +-10, MQ-135 1600 +-100). WARN va ALARM la tam, thay bang so do khi
   xi gas bat lua / dua nhang lai gan (xem so ADC o man hinh menu) */
#define GAS_BASE      640
#define GAS_WARN      1200
#define GAS_ALARM     1800
#define SMOKE_BASE    1700
#define SMOKE_WARN    2200
#define SMOKE_ALARM   2800

#define WARMUP_S      180u          /* MQ nong may 3 phut, so do chua tin duoc */
#define ENV_MS        2000u
#define STATE_MS      10000u
#define EVT_RETRY_MS  3000u
#define SHT_STALE_MS  7000u
#define NET_STALE_MS  15000u
#define LINE_MAX      80
#define EVT_SLOTS     8
#define RES_SLOTS     8
#define DONE_SLOTS    4
#define ID_MAX        40           /* du cho id dang UUID (36 ky tu) */
#define PIN_RETRY_MS  5000u
#define PIN_GIVEUP_MS 90000u

typedef struct { uint16_t seq; uint8_t type, src; } evt_item_t;
typedef struct { char id[ID_MAX + 1]; uint8_t res; } done_t;

/* ---- nhan: ngat day vao vong dem ---- */
static volatile uint8_t  rxbuf[256];
static volatile uint8_t  rx_head;
static uint8_t           rx_tail;
static uint8_t           rx_byte;

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance != USART2) return;
  uint8_t next = (uint8_t)(rx_head + 1);
  if (next != rx_tail) {
    rxbuf[rx_head] = rx_byte;
    rx_head = next;
  }
  HAL_UART_Receive_IT(huart, &rx_byte, 1);
}

/* ---- trang thai ---- */
static char       line[LINE_MAX + 1];
static uint8_t    line_len, line_bad;
static char       tx[LINE_MAX + 1];
static char       resq[RES_SLOTS][ID_MAX + 12]; /* hang doi RES cho gui */
static uint8_t    res_head, res_tail, res_count;

static evt_item_t evq[EVT_SLOTS];
static uint8_t    ev_count;
static uint16_t   ev_seq;
static uint32_t   t_ev;
static uint8_t    ev_sent;

static done_t     done[DONE_SLOTS];          /* lenh da lam, de khong lam lai khi ESP gui lap */
static uint8_t    done_next;

/* ma vua doi tren kit, cho ESP bao len server. Chi giu trong RAM va xoa ngay khi xong */
static struct {
  uint16_t seq;
  uint8_t  pending, sent;
  uint32_t t0, t_send;
  char     old_code[PIN_MAX + 1], new_code[PIN_MAX + 1];
} ps;
static uint8_t    pin_unsynced;

static uint8_t    net;
static uint32_t   t_net;
static uint32_t   t_env, t_state, t_boot;
static uint8_t    last_state = 0xFF;
static uint32_t   sht_seen, t_sht;

uint16_t link_level(uint16_t adc, uint16_t base, uint16_t warn, uint16_t alarm)
{
  uint32_t v = adc;
  if (v <= base)  return (uint16_t)(v * 20u / base);
  if (v <= warn)  return (uint16_t)(20u + (v - base) * 100u / (uint32_t)(warn - base));
  if (v <= alarm) return (uint16_t)(120u + (v - warn) * 80u / (uint32_t)(alarm - warn));
  if (v >= 4095u) return 500;
  return (uint16_t)(200u + (v - alarm) * 300u / (uint32_t)(4095u - alarm));
}

void link_init(void)
{
  HAL_GPIO_WritePin(ESP_PWR_GPIO_Port, ESP_PWR_Pin, GPIO_PIN_SET);   /* cap nguon ESP */
  rx_head = rx_tail = 0;
  line_len = line_bad = 0;
  res_head = res_tail = res_count = 0;
  ev_count = 0;
  ev_sent = 0;
  net = 0;
  t_boot = HAL_GetTick();
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

uint16_t link_gas_level(void)
{
  return link_level(mq_gas(), GAS_BASE, GAS_WARN, GAS_ALARM);
}

uint16_t link_smoke_level(void)
{
  return link_level(mq_smoke(), SMOKE_BASE, SMOKE_WARN, SMOKE_ALARM);
}

uint16_t link_warmup_s(void)
{
  uint32_t up = (HAL_GetTick() - t_boot) / 1000u;
  return up < WARMUP_S ? (uint16_t)(WARMUP_S - up) : 0u;
}

uint8_t link_sht_ok(void)
{
  return sht_seen && (HAL_GetTick() - t_sht < SHT_STALE_MS);
}

void link_event(evt_t type, src_t src)
{
  if (ev_count == EVT_SLOTS) {                 /* day: bo su kien cu nhat */
    memmove(&evq[0], &evq[1], sizeof evq - sizeof evq[0]);
    ev_count--;
    ev_sent = 0;
  }
  evq[ev_count].seq = ++ev_seq;
  evq[ev_count].type = (uint8_t)type;
  evq[ev_count].src = (uint8_t)src;
  ev_count++;
}

uint8_t link_wifi_ok(void)
{
  return net && HAL_GetTick() - t_net < NET_STALE_MS;
}

void link_pin_changed(const char *old_code, const char *new_code)
{
  ps.seq++;
  snprintf(ps.old_code, sizeof ps.old_code, "%s", old_code);
  snprintf(ps.new_code, sizeof ps.new_code, "%s", new_code);
  ps.pending = 1;
  ps.sent = 0;
  ps.t0 = HAL_GetTick();
  pin_unsynced = 0;
}

uint8_t link_pin_unsynced(void)
{
  return pin_unsynced;
}

static void pin_finish(uint8_t ok, const char *msg)
{
  ps.pending = 0;
  memset(ps.old_code, 0, sizeof ps.old_code);
  memset(ps.new_code, 0, sizeof ps.new_code);
  pin_unsynced = !ok;
  ui_toast(msg, ok ? UI_GOOD : UI_WARN);
}

/* ---- gui: mot dong moi lan, khong cho ---- */
static uint8_t tx_ready(void)
{
  return huart2.gState == HAL_UART_STATE_READY;
}

static void tx_send(void)
{
  HAL_UART_Transmit_IT(&huart2, (uint8_t *)tx, (uint16_t)strlen(tx));
}

/* ---- lenh tu app ---- */
static const char *res_name(uint8_t r)
{
  return r == DOOR_OK ? "OK" : r == DOOR_BUSY ? "BUSY" : "ERR";
}

static char *next_field(char **p)
{
  char *s = *p;
  if (!s) return NULL;
  char *c = strchr(s, ',');
  if (c) { *c = 0; *p = c + 1; } else *p = NULL;
  return s;
}

static uint8_t run_command(char *name, char *rest)
{
  if (!strcmp(name, "LIGHT")) {
    char *n = next_field(&rest);
    char *v = next_field(&rest);
    if (!n || !v || (strcmp(n, "1") && strcmp(n, "2")) || (strcmp(v, "0") && strcmp(v, "1"))) return DOOR_ERR;
    relay_light_set((uint8_t)(n[0] - '0'), (uint8_t)(v[0] - '0'));
    return DOOR_OK;
  }
  if (!strcmp(name, "MUTE") || !strcmp(name, "SAFE")) {
    alarm_mute();                              /* SAFE tu app chi tat coi, van tiep tuc do */
    return DOOR_OK;
  }
  if (!strcmp(name, "UNMUTE")) {
    alarm_unmute();
    return DOOR_OK;
  }
  if (!strcmp(name, "UNLOCK")) {
    char *pin = next_field(&rest);
    return pin ? (uint8_t)door_app_unlock(pin) : DOOR_ERR;
  }
  if (!strcmp(name, "SETPIN")) {
    char *old = next_field(&rest);
    char *new_pin = next_field(&rest);
    uint8_t r = (old && new_pin) ? (uint8_t)door_app_setpin(old, new_pin) : DOOR_ERR;
    if (r == DOOR_OK) pin_unsynced = 0;
    return r;
  }
  return DOOR_ERR;
}

static void on_command(char *args)
{
  char *id = next_field(&args);
  char *name = next_field(&args);
  if (!id || !name || !id[0] || strlen(id) > ID_MAX) return;

  uint8_t i;
  for (i = 0; i < DONE_SLOTS; i++)
    if (!strcmp(done[i].id, id)) break;

  if (i == DONE_SLOTS) {                       /* lenh moi */
    i = done_next;
    done_next = (uint8_t)((done_next + 1) % DONE_SLOTS);
    done[i].res = run_command(name, args);
    strcpy(done[i].id, id);
  }
  if (res_count == RES_SLOTS) {                /* day: bo RES cu nhat */
    res_tail = (uint8_t)((res_tail + 1) % RES_SLOTS);
    res_count--;
  }
  snprintf(resq[res_head], sizeof resq[0], "RES:%s,%s\n", done[i].id, res_name(done[i].res));
  res_head = (uint8_t)((res_head + 1) % RES_SLOTS);
  res_count++;
}

static void on_line(char *s)
{
  if (!strncmp(s, "ACK:", 4)) {
    uint16_t seq = (uint16_t)strtoul(s + 4, NULL, 10);
    if (ev_count && evq[0].seq == seq) {
      memmove(&evq[0], &evq[1], sizeof evq - sizeof evq[0]);
      ev_count--;
      ev_sent = 0;
    }
  } else if (!strncmp(s, "NET:", 4)) {
    net = s[4] == '1';
    t_net = HAL_GetTick();
  } else if (!strncmp(s, "PINRES:", 7)) {
    char *end;
    uint16_t seq = (uint16_t)strtoul(s + 7, &end, 10);
    if (!ps.pending || seq != ps.seq || *end != ',') return;
    if (!strcmp(end + 1, "OK")) pin_finish(1, "Da doi ma tren app");
    else if (!strcmp(end + 1, "OFF")) pin_finish(0, "ESP chua co tai khoan app");
    else pin_finish(0, "App chua nhan ma moi");
  } else if (!strncmp(s, "CMD:", 4)) {
    on_command(s + 4);
  }
}

static void read_lines(void)
{
  while (rx_tail != rx_head) {
    char c = (char)rxbuf[rx_tail];
    rx_tail = (uint8_t)(rx_tail + 1);

    if (c == '\n') {
      line[line_len] = 0;
      if (!line_bad && line_len) on_line(line);
      line_len = line_bad = 0;
    } else if (c == '\r') {
      continue;
    } else if (c < 0x20 || c > 0x7E || line_len >= LINE_MAX) {
      line_bad = 1;                            /* rac luc ESP khoi dong, hoac dong qua dai */
    } else {
      line[line_len++] = c;
    }
  }
}

/* ---- cac ban tin dinh ky ---- */
static void build_env(void)
{
  unsigned warm = link_warmup_s();
  char th[16] = ",";
  char mq[12] = ",";                           /* de trong khi MQ con dang lam nong */

  if (link_sht_ok())
    snprintf(th, sizeof th, "%d,%d", shtc3.temp_x10, shtc3.humi_x10);
  if (!warm)
    snprintf(mq, sizeof mq, "%u,%u", link_gas_level(), link_smoke_level());
  snprintf(tx, sizeof tx, "ENV:%s,%s,%u\n", th, mq, warm);
}

static const char *evt_name(uint8_t t)
{
  static const char *const n[] = { "", "OPEN", "PINLOCK", "CARD", "GAS", "FIRE", "SAFE", "FAULT" };
  return t < sizeof n / sizeof n[0] ? n[t] : "";
}

static const char *src_name(uint8_t s)
{
  static const char *const n[] = { "", "CARD", "CODE", "KEY", "APP", "FIRE" };
  return s < sizeof n / sizeof n[0] ? n[s] : "";
}

void link_task(void)
{
  uint32_t now = HAL_GetTick();

  if (huart2.RxState == HAL_UART_STATE_READY)  /* loi tran lam HAL dung nhan: bat lai */
    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
  read_lines();

  if (shtc3.ok_count != sht_seen) {
    sht_seen = shtc3.ok_count;
    t_sht = now;
  }

  if (ps.pending && now - ps.t0 >= PIN_GIVEUP_MS)
    pin_finish(0, "App chua nhan ma moi");

  if (!tx_ready()) return;

  uint8_t alarm = (uint8_t)alarm_state();
  uint8_t state = (uint8_t)(relay_light_get(1) | (relay_light_get(2) << 1) |
                            (relay_lock_is_on() << 2) | (alarm << 3));

  if (res_count) {
    strcpy(tx, resq[res_tail]);
    res_tail = (uint8_t)((res_tail + 1) % RES_SLOTS);
    res_count--;
    tx_send();
  } else if (ps.pending && (!ps.sent || now - ps.t_send >= PIN_RETRY_MS)) {
    snprintf(tx, sizeof tx, "PIN:%u,%s,%s\n", ps.seq, ps.old_code, ps.new_code);
    ps.sent = 1;
    ps.t_send = now;
    tx_send();
  } else if (ev_count && (!ev_sent || now - t_ev >= EVT_RETRY_MS)) {
    const evt_item_t *e = &evq[0];
    if (e->src)
      snprintf(tx, sizeof tx, "EVT:%u,%s,%s\n", e->seq, evt_name(e->type), src_name(e->src));
    else
      snprintf(tx, sizeof tx, "EVT:%u,%s\n", e->seq, evt_name(e->type));
    ev_sent = 1;
    t_ev = now;
    tx_send();
  } else if (state != last_state || now - t_state >= STATE_MS) {
    snprintf(tx, sizeof tx, "STATE:%u,%u,%u,%u\n",
             state & 1u, (state >> 1) & 1u, (state >> 2) & 1u, alarm);
    last_state = state;
    t_state = now;
    tx_send();
  } else if (now - t_env >= ENV_MS) {
    t_env = now;
    build_env();
    tx_send();
  }
}
