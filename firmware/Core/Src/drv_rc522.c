/* RC522 qua SPI phan mem. Chan RST cua module noi thang 3V3 (reset bang lenh) */
#include <string.h>
#include "drv_rc522.h"

#define GONE_MS    500u          /* khong thay the lau hon muc nay = the da rut ra */
#define CHECK_MS   500u          /* chu ky kiem tra chip con chay dung */

static uint8_t  last_uid[10], last_len;
static uint8_t  resetting;
static uint32_t last_seen, t_check, t_reset;

enum {
  CommandReg = 0x01, ComIrqReg = 0x04, DivIrqReg = 0x05, ErrorReg = 0x06,
  FIFODataReg = 0x09, FIFOLevelReg = 0x0A, BitFramingReg = 0x0D, CollReg = 0x0E,
  ModeReg = 0x11, TxModeReg = 0x12, RxModeReg = 0x13, TxControlReg = 0x14,
  TxASKReg = 0x15, CRCResultRegH = 0x21, CRCResultRegL = 0x22, ModWidthReg = 0x24,
  RFCfgReg = 0x26, TModeReg = 0x2A, TPrescalerReg = 0x2B, TReloadRegH = 0x2C,
  TReloadRegL = 0x2D, VersionReg = 0x37
};
enum { CMD_IDLE = 0x00, CMD_CALCCRC = 0x03, CMD_TRANSCEIVE = 0x0C, CMD_SOFTRESET = 0x0F };

static void cs(GPIO_PinState s) { HAL_GPIO_WritePin(RC_CS_GPIO_Port, RC_CS_Pin, s); }

static uint8_t spi_byte(uint8_t out)
{
  uint8_t in = 0;

  for (int i = 7; i >= 0; i--) {
    HAL_GPIO_WritePin(RC_MOSI_GPIO_Port, RC_MOSI_Pin, ((out >> i) & 1) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(RC_SCK_GPIO_Port, RC_SCK_Pin, GPIO_PIN_SET);
    in = (uint8_t)(in << 1);
    if (HAL_GPIO_ReadPin(RC_MISO_GPIO_Port, RC_MISO_Pin) == GPIO_PIN_SET) in |= 1;
    HAL_GPIO_WritePin(RC_SCK_GPIO_Port, RC_SCK_Pin, GPIO_PIN_RESET);
  }
  return in;
}

static void wr(uint8_t reg, uint8_t val)
{
  cs(GPIO_PIN_RESET);
  spi_byte((uint8_t)((reg << 1) & 0x7E));
  spi_byte(val);
  cs(GPIO_PIN_SET);
}

static uint8_t rd(uint8_t reg)
{
  cs(GPIO_PIN_RESET);
  spi_byte((uint8_t)(((reg << 1) & 0x7E) | 0x80));
  uint8_t v = spi_byte(0);
  cs(GPIO_PIN_SET);
  return v;
}

static uint8_t transceive(const uint8_t *tx, uint8_t txlen, uint8_t txbits, uint8_t *rx, uint8_t *rxlen)
{
  wr(CommandReg, CMD_IDLE);
  wr(ComIrqReg, 0x7F);
  wr(FIFOLevelReg, 0x80);
  for (int i = 0; i < txlen; i++) wr(FIFODataReg, tx[i]);
  wr(BitFramingReg, txbits);
  wr(CommandReg, CMD_TRANSCEIVE);
  wr(BitFramingReg, (uint8_t)(txbits | 0x80));          /* StartSend */

  uint32_t t0 = HAL_GetTick();
  for (;;) {
    uint8_t irq = rd(ComIrqReg);
    if (irq & 0x30) break;                              /* da nhan xong */
    if ((irq & 0x01) || HAL_GetTick() - t0 > 10) return 0; /* het gio: khong co the */
  }
  if (rd(ErrorReg) & 0x13) return 0;

  uint8_t n = rd(FIFOLevelReg);
  if (n == 0 || n > *rxlen) return 0;
  for (int i = 0; i < n; i++) rx[i] = rd(FIFODataReg);
  *rxlen = n;
  return 1;
}

static uint8_t crc_a(const uint8_t *data, uint8_t len, uint8_t out[2])
{
  wr(CommandReg, CMD_IDLE);
  wr(DivIrqReg, 0x04);
  wr(FIFOLevelReg, 0x80);
  for (int i = 0; i < len; i++) wr(FIFODataReg, data[i]);
  wr(CommandReg, CMD_CALCCRC);

  uint32_t t0 = HAL_GetTick();
  while (!(rd(DivIrqReg) & 0x04)) {
    if (HAL_GetTick() - t0 > 10) return 0;
  }
  wr(CommandReg, CMD_IDLE);
  out[0] = rd(CRCResultRegL);
  out[1] = rd(CRCResultRegH);
  return 1;
}

/* Cho the ve trang thai ngu; lan hoi sau dung WUPA de danh thuc lai */
static void halt_card(void)
{
  uint8_t cmd[4] = { 0x50, 0x00, 0, 0 };
  uint8_t rx[4], len = sizeof rx;

  if (crc_a(cmd, 2, &cmd[2])) transceive(cmd, 4, 0, rx, &len);
}

uint8_t rc522_version(void)
{
  return rd(VersionReg);
}

static void configure(void)
{
  wr(TxModeReg, 0x00);
  wr(RxModeReg, 0x00);
  wr(ModWidthReg, 0x26);
  wr(TModeReg, 0x80);          /* timer tu chay sau khi phat */
  wr(TPrescalerReg, 0xA9);     /* 40 kHz */
  wr(TReloadRegH, 0x00);
  wr(TReloadRegL, 200);        /* cho the toi da 5 ms */
  wr(TxASKReg, 0x40);
  wr(ModeReg, 0x3D);
  wr(CollReg, 0x00);
  wr(RFCfgReg, 0x70);                                     /* do nhay thu toi da 48 dB */
  wr(TxControlReg, (uint8_t)(rd(TxControlReg) | 0x03));   /* bat anten */
}

uint8_t rc522_init(void)
{
  cs(GPIO_PIN_SET);
  HAL_GPIO_WritePin(RC_SCK_GPIO_Port, RC_SCK_Pin, GPIO_PIN_RESET);

  wr(CommandReg, CMD_SOFTRESET);
  HAL_Delay(50);
  configure();
  resetting = 0;
  last_len = 0;
  return rc522_version();
}

/* Chip co the tu reset khi nguon bi sut (relay, chot hut) va tat anten:
   phat hien thi reset lai, khong dung cho. Tra ve 1 neu dang ban reset */
static uint8_t recover(void)
{
  uint32_t now = HAL_GetTick();

  if (resetting) {
    if (now - t_reset >= 50) {
      configure();
      resetting = 0;
    }
    return 1;
  }
  if (now - t_check < CHECK_MS) return 0;
  t_check = now;

  uint8_t v = rc522_version();
  if (v != 0x00 && v != 0xFF && (rd(TxControlReg) & 0x03) == 0x03) return 0;
  wr(CommandReg, CMD_SOFTRESET);
  resetting = 1;
  t_reset = now;
  return 1;
}

/* Doc UID cua the dang o dau doc (ke ca the da ngu). 0 neu khong co */
static uint8_t select_card(uint8_t uid[10])
{
  static const uint8_t sel[2] = { 0x93, 0x95 };
  uint8_t cmd[9], rx[10], len, n = 0;

  cmd[0] = 0x52;                                   /* WUPA, 7 bit */
  len = sizeof rx;
  if (!transceive(cmd, 1, 7, rx, &len) || len != 2) return 0;

  for (int level = 0; level < 2; level++) {
    cmd[0] = sel[level];
    cmd[1] = 0x20;                                 /* anticollision */
    len = sizeof rx;
    if (!transceive(cmd, 2, 0, rx, &len) || len != 5) return 0;
    if ((rx[0] ^ rx[1] ^ rx[2] ^ rx[3]) != rx[4]) return 0;

    cmd[1] = 0x70;                                 /* select */
    for (int i = 0; i < 5; i++) cmd[2 + i] = rx[i];
    if (!crc_a(cmd, 7, &cmd[7])) return 0;

    for (int i = (rx[0] == 0x88) ? 1 : 0; i < 4; i++) uid[n++] = rx[i];

    len = sizeof rx;
    if (!transceive(cmd, 9, 0, rx, &len) || len != 3) return 0;  /* SAK + CRC */
    if (!(rx[0] & 0x04)) {                         /* UID da du */
      halt_card();
      return n;
    }
  }
  return 0;
}

uint8_t rc522_read_uid(uint8_t uid[10])
{
  uint8_t cur[10];

  if (recover()) return 0;

  uint8_t n = select_card(cur);
  if (n == 0) return 0;

  uint32_t now = HAL_GetTick();
  uint8_t same = n == last_len && memcmp(cur, last_uid, n) == 0 && now - last_seen < GONE_MS;
  memcpy(last_uid, cur, n);
  last_len = n;
  last_seen = now;
  if (same) return 0;                              /* the van dang ap vao: da bao roi */

  memcpy(uid, cur, n);
  return n;
}
