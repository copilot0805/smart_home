#ifndef DRV_STORE_H
#define DRV_STORE_H

#include "main.h"

#define CARD_SLOTS   20
#define UID_MAX      10
#define PIN_MIN      4
#define PIN_MAX      6
#define PIN_DEFAULT  "1234"     /* phai doi truoc khi dung de mo cua */

typedef enum { STORE_OK, STORE_EXISTS, STORE_FULL, STORE_NOT_FOUND, STORE_ERR } store_res_t;

/* Loai su kien va nguon mo cua, trung ten voi ban tin EVT trong dac ta */
typedef enum { EVT_OPEN = 1, EVT_PINLOCK, EVT_CARD, EVT_GAS, EVT_FIRE, EVT_SAFE, EVT_FAULT } evt_t;
typedef enum { SRC_NONE, SRC_CARD, SRC_CODE, SRC_KEY, SRC_APP, SRC_FIRE } src_t;

uint8_t     store_init(void);                    /* 0 = khong doc/ghi duoc EEPROM */
uint8_t     store_ok(void);

uint8_t     store_pin_is_default(void);
uint8_t     store_pin_check(const char *pin);    /* 1 = dung ma */
store_res_t store_pin_set(const char *pin);

uint8_t     store_card_known(const uint8_t *uid, uint8_t len);
uint8_t     store_card_count(void);
store_res_t store_card_add(const uint8_t *uid, uint8_t len);
store_res_t store_card_remove(const uint8_t *uid, uint8_t len);
store_res_t store_card_clear(void);

void        store_log(uint8_t type, uint8_t arg);   /* nhat ky vong 100 muc, kem gio */

#endif
