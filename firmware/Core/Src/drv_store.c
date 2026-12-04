/* Du lieu trong EEPROM:
     0x0000  ban ghi cua (ma bam + the), ban A
     0x0200  ban B (du phong: mat dien giua chung van con mot ban lanh)
     0x0400  nhat ky 100 muc x 8 byte
   Ma cua chi luu dang SHA-256 co salt. */
#include <stddef.h>
#include <string.h>
#include "drv_store.h"
#include "drv_eeprom.h"
#include "drv_rtc.h"
#include "sha256.h"

#define ADDR_A     0x0000u
#define ADDR_B     0x0200u
#define LOG_ADDR   0x0400u
#define LOG_N      100u
#define MAGIC      0x534D4831u      /* "SMH1" */
#define VERSION    1u

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint8_t  pin_default;
  uint8_t  reserved;
  uint8_t  salt[8];
  uint8_t  hash[32];
  struct {
    uint8_t len;                    /* 0 = o trong */
    uint8_t uid[UID_MAX];
  } card[CARD_SLOTS];
  uint32_t crc;
} rec_t;

_Static_assert(sizeof(rec_t) <= ADDR_B - ADDR_A, "ban ghi qua lon");

typedef struct {
  uint16_t seq;                     /* 0xFFFF = chua ghi */
  uint8_t  type, arg;
  uint8_t  month, day, hour, min;
} log_t;

static rec_t   rec;
static uint8_t ready;
static uint8_t  log_pos;
static uint16_t log_seq;

static uint32_t crc32(const void *data, uint32_t len)
{
  const uint8_t *p = (const uint8_t *)data;
  uint32_t c = 0xFFFFFFFFu;

  while (len--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

static uint8_t valid(const rec_t *r)
{
  return r->magic == MAGIC && r->version == VERSION && r->crc == crc32(r, offsetof(rec_t, crc));
}

static uint8_t save(void)
{
  rec.crc = crc32(&rec, offsetof(rec_t, crc));
  uint8_t a = ee_write(ADDR_A, &rec, sizeof rec);
  uint8_t b = ee_write(ADDR_B, &rec, sizeof rec);
  return a && b;
}

static void hash_pin(const uint8_t salt[8], const char *pin, uint8_t out[32])
{
  uint8_t msg[8 + PIN_MAX];
  uint8_t n = 0;

  memcpy(msg, salt, 8);
  while (n < PIN_MAX && pin[n]) { msg[8 + n] = (uint8_t)pin[n]; n++; }
  sha256_short(msg, (uint8_t)(8 + n), out);
  memset(msg, 0, sizeof msg);
}

/* Salt khong can bi mat, chi can khac nhau giua cac lan dat ma */
static void new_salt(uint8_t salt[8])
{
  uint32_t seed[6] = { HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2(),
                       HAL_GetTick(), SysTick->VAL, 0 };
  uint8_t h[32];

  memcpy(&seed[5], rec.salt, 4);
  sha256_short(seed, sizeof seed, h);
  memcpy(salt, h, 8);
}

static void set_hash(const char *pin)
{
  new_salt(rec.salt);
  hash_pin(rec.salt, pin, rec.hash);
}

static void log_scan(void)
{
  static log_t all[LOG_N];
  uint16_t best_seq = 0;
  uint8_t best = 0, found = 0;

  log_pos = 0;
  log_seq = 0;
  if (!ee_read(LOG_ADDR, all, sizeof all)) return;

  for (uint8_t i = 0; i < LOG_N; i++) {
    if (all[i].seq == 0xFFFF) continue;
    if (!found || (int16_t)(all[i].seq - best_seq) > 0) {
      best_seq = all[i].seq;
      best = i;
      found = 1;
    }
  }
  if (found) {
    log_pos = (uint8_t)((best + 1) % LOG_N);
    log_seq = (uint16_t)(best_seq + 1);
    if (log_seq == 0xFFFF) log_seq = 0;
  }
}

uint8_t store_init(void)
{
  rec_t b;

  ready = 0;
  if (!ee_read(ADDR_A, &rec, sizeof rec)) return 0;    /* loi I2C: khong ghi de gi ca */

  if (!valid(&rec)) {
    if (!ee_read(ADDR_B, &b, sizeof b)) return 0;
    if (valid(&b)) {
      rec = b;                                         /* ban A hong: lay ban B */
    } else {                                           /* lan dau: nap mac dinh */
      memset(&rec, 0, sizeof rec);
      rec.magic = MAGIC;
      rec.version = VERSION;
      rec.pin_default = 1;
      set_hash(PIN_DEFAULT);
    }
    if (!save()) return 0;
  }
  ready = 1;
  log_scan();
  return 1;
}

uint8_t store_ok(void)             { return ready; }
uint8_t store_pin_is_default(void) { return ready && rec.pin_default; }

uint8_t store_pin_check(const char *pin)
{
  uint8_t h[32], diff = 0;
  size_t n = strlen(pin);

  if (!ready || n < PIN_MIN || n > PIN_MAX) return 0;
  hash_pin(rec.salt, pin, h);
  for (int i = 0; i < 32; i++) diff |= (uint8_t)(h[i] ^ rec.hash[i]);
  return diff == 0;
}

store_res_t store_pin_set(const char *pin)
{
  size_t n = strlen(pin);

  if (!ready || n < PIN_MIN || n > PIN_MAX) return STORE_ERR;
  set_hash(pin);
  rec.pin_default = 0;
  return save() ? STORE_OK : STORE_ERR;
}

static int find_card(const uint8_t *uid, uint8_t len)
{
  if (len == 0 || len > UID_MAX) return -1;
  for (int i = 0; i < CARD_SLOTS; i++) {
    if (rec.card[i].len == len && memcmp(rec.card[i].uid, uid, len) == 0) return i;
  }
  return -1;
}

uint8_t store_card_known(const uint8_t *uid, uint8_t len)
{
  return ready && find_card(uid, len) >= 0;
}

uint8_t store_card_count(void)
{
  uint8_t n = 0;

  for (int i = 0; ready && i < CARD_SLOTS; i++) {
    if (rec.card[i].len) n++;
  }
  return n;
}

store_res_t store_card_add(const uint8_t *uid, uint8_t len)
{
  if (!ready || len == 0 || len > UID_MAX) return STORE_ERR;
  if (find_card(uid, len) >= 0) return STORE_EXISTS;

  for (int i = 0; i < CARD_SLOTS; i++) {
    if (rec.card[i].len == 0) {
      rec.card[i].len = len;
      memcpy(rec.card[i].uid, uid, len);
      return save() ? STORE_OK : STORE_ERR;
    }
  }
  return STORE_FULL;
}

store_res_t store_card_remove(const uint8_t *uid, uint8_t len)
{
  if (!ready) return STORE_ERR;
  int i = find_card(uid, len);
  if (i < 0) return STORE_NOT_FOUND;
  memset(&rec.card[i], 0, sizeof rec.card[i]);
  return save() ? STORE_OK : STORE_ERR;
}

store_res_t store_card_clear(void)
{
  if (!ready) return STORE_ERR;
  memset(rec.card, 0, sizeof rec.card);
  return save() ? STORE_OK : STORE_ERR;
}

void store_log(uint8_t type, uint8_t arg)
{
  log_t e = { log_seq, type, arg, 0, 0, 0, 0 };
  rtc_time_t t;

  if (!ready) return;
  if (rtc_read(&t)) {
    e.month = t.month;
    e.day = t.day;
    e.hour = t.hour;
    e.min = t.min;
  }
  if (!ee_write((uint16_t)(LOG_ADDR + log_pos * sizeof e), &e, sizeof e)) return;
  log_pos = (uint8_t)((log_pos + 1) % LOG_N);
  if (++log_seq == 0xFFFF) log_seq = 0;
}
