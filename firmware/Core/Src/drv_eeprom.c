#include "drv_eeprom.h"

extern I2C_HandleTypeDef hi2c1;

#define EE_DEV    0xA0u
#define EE_PAGE   128u

uint8_t ee_read(uint16_t addr, void *buf, uint16_t len)
{
  return HAL_I2C_Mem_Read(&hi2c1, EE_DEV, addr, I2C_MEMADD_SIZE_16BIT,
                          (uint8_t *)buf, len, 200) == HAL_OK;
}

/* EEPROM khong tra loi (NACK) trong luc dang ghi: hoi lai toi khi xong */
static uint8_t wait_ready(void)
{
  uint32_t t0 = HAL_GetTick();

  while (HAL_I2C_IsDeviceReady(&hi2c1, EE_DEV, 1, 5) != HAL_OK) {
    if (HAL_GetTick() - t0 > 20) return 0;
  }
  return 1;
}

uint8_t ee_write(uint16_t addr, const void *buf, uint16_t len)
{
  const uint8_t *p = (const uint8_t *)buf;

  while (len) {
    uint16_t n = (uint16_t)(EE_PAGE - addr % EE_PAGE);   /* khong ghi vuot ranh gioi trang */
    if (n > len) n = len;
    if (HAL_I2C_Mem_Write(&hi2c1, EE_DEV, addr, I2C_MEMADD_SIZE_16BIT,
                          (uint8_t *)p, n, 100) != HAL_OK) return 0;
    if (!wait_ready()) return 0;
    addr = (uint16_t)(addr + n);
    p += n;
    len = (uint16_t)(len - n);
  }
  return 1;
}
