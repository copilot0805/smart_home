/* Cam ung XPT2046, SPI phan mem (Lab 7):
   T_CLK PG8, T_CS PG7, T_MOSI PC9, T_MISO PC12, T_PEN PC8 (muc thap = dang cham).
   Do tre dung bo dem chu ky DWT nen doi clock khong phai sua. */
#include <string.h>
#include "drv_touch.h"
#include "drv_lcd.h"

extern I2C_HandleTypeDef hi2c1;

#define EE_DEV        0xA0u        /* AT24C512 */
#define EE_CAL_ADDR   0xFF80u
#define CAL_MAGIC     0x54433031u
#define SAMPLES       7

typedef struct {
  uint32_t magic;
  float    k[6];                   /* x = k0*rx + k1*ry + k2 ; y = k3*rx + k4*ry + k5 */
  uint32_t check;
} cal_rec_t;

/* Mac dinh khi chua can chinh: gia tri tho 200..3900 phu het man hinh */
static float k[6] = {
  240.0f / 3700.0f, 0.0f, -200.0f * 240.0f / 3700.0f,
  0.0f, 320.0f / 3700.0f, -200.0f * 320.0f / 3700.0f
};

static void delay_us(uint32_t us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (SystemCoreClock / 1000000u);
  while (DWT->CYCCNT - start < ticks) { }
}

static void clk(GPIO_PinState s) { HAL_GPIO_WritePin(T_CLK_GPIO_Port, T_CLK_Pin, s); }
static void cs(GPIO_PinState s)  { HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, s); }

/* Gui 8 bit lenh roi doc 16 bit; 12 bit ket qua nam o bit 14..3 */
static uint16_t convert(uint8_t cmd)
{
  uint16_t v = 0;

  cs(GPIO_PIN_RESET);
  for (int i = 7; i >= 0; i--) {
    HAL_GPIO_WritePin(T_MOSI_GPIO_Port, T_MOSI_Pin, ((cmd >> i) & 1) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    delay_us(1);
    clk(GPIO_PIN_SET);
    delay_us(1);
    clk(GPIO_PIN_RESET);
  }
  for (int i = 0; i < 16; i++) {
    delay_us(1);
    clk(GPIO_PIN_SET);
    v = (uint16_t)(v << 1);
    if (HAL_GPIO_ReadPin(T_MISO_GPIO_Port, T_MISO_Pin) == GPIO_PIN_SET) v |= 1;
    delay_us(1);
    clk(GPIO_PIN_RESET);
  }
  cs(GPIO_PIN_SET);
  return (uint16_t)((v >> 3) & 0x0FFF);
}

/* Doc nhieu lan, sap xep, lay trung binh 3 gia tri giua de loc nhieu */
static uint16_t read_axis(uint8_t cmd)
{
  uint16_t s[SAMPLES];

  convert(cmd);                                  /* bo lan dau sau khi doi kenh */
  for (int i = 0; i < SAMPLES; i++) {
    uint16_t v = convert(cmd);
    int j = i;
    for (; j > 0 && s[j - 1] > v; j--) s[j] = s[j - 1];
    s[j] = v;
  }
  return (uint16_t)((s[2] + s[3] + s[4]) / 3);
}

uint8_t touch_pressed(void)
{
  return HAL_GPIO_ReadPin(T_PEN_GPIO_Port, T_PEN_Pin) == GPIO_PIN_RESET;
}

uint8_t touch_read_raw(uint16_t *rx, uint16_t *ry)
{
  if (!touch_pressed()) return 0;
  uint16_t x = read_axis(0xD0);
  uint16_t y = read_axis(0x90);
  if (!touch_pressed()) return 0;                /* nha tay giua chung: bo */
  *rx = x;
  *ry = y;
  return 1;
}

static uint16_t clamp(float v, uint16_t max)
{
  if (v < 0.0f) return 0;
  if (v > (float)max) return max;
  return (uint16_t)(v + 0.5f);
}

uint8_t touch_to_screen(uint16_t rx, uint16_t ry, uint16_t *x, uint16_t *y)
{
  if (rx < 50 || rx > 4050 || ry < 50 || ry > 4050) return 0;
  *x = clamp(k[0] * rx + k[1] * ry + k[2], LCD_WIDTH - 1);
  *y = clamp(k[3] * rx + k[4] * ry + k[5], LCD_HEIGHT - 1);
  return 1;
}

uint8_t touch_read(uint16_t *x, uint16_t *y)
{
  uint16_t rx, ry;
  return touch_read_raw(&rx, &ry) && touch_to_screen(rx, ry, x, y);
}

static uint32_t checksum(const cal_rec_t *r)
{
  uint32_t w[7], sum = 0xA5A5A5A5u;
  memcpy(w, r, sizeof w);                        /* magic + 6 he so */
  for (int i = 0; i < 7; i++) sum = (sum << 5 | sum >> 27) ^ w[i];
  return sum;
}

uint8_t touch_calibrate(const uint16_t raw[3][2], const uint16_t scr[3][2])
{
  float x0 = raw[0][0], y0 = raw[0][1];
  float x1 = raw[1][0], y1 = raw[1][1];
  float x2 = raw[2][0], y2 = raw[2][1];

  float det = (x0 - x2) * (y1 - y2) - (x1 - x2) * (y0 - y2);
  if (det > -100000.0f && det < 100000.0f) return 0;   /* 3 diem trung hoac thang hang */

  for (int axis = 0; axis < 2; axis++) {
    float s0 = scr[0][axis], s1 = scr[1][axis], s2 = scr[2][axis];
    float a = ((s0 - s2) * (y1 - y2) - (s1 - s2) * (y0 - y2)) / det;
    float b = ((x0 - x2) * (s1 - s2) - (x1 - x2) * (s0 - s2)) / det;
    k[axis * 3 + 0] = a;
    k[axis * 3 + 1] = b;
    k[axis * 3 + 2] = s2 - a * x2 - b * y2;
  }

  cal_rec_t r;
  r.magic = CAL_MAGIC;
  memcpy(r.k, k, sizeof k);
  r.check = checksum(&r);
  if (HAL_I2C_Mem_Write(&hi2c1, EE_DEV, EE_CAL_ADDR, I2C_MEMADD_SIZE_16BIT,
                        (uint8_t *)&r, sizeof r, 100) == HAL_OK) {
    HAL_Delay(10);                               /* EEPROM ghi xong sau toi da 5 ms */
  }
  return 1;
}

void touch_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  cs(GPIO_PIN_SET);
  clk(GPIO_PIN_RESET);
  convert(0xD0);                                 /* dua XPT2046 ve che do bao cham (PEN) */

  cal_rec_t r;
  if (HAL_I2C_Mem_Read(&hi2c1, EE_DEV, EE_CAL_ADDR, I2C_MEMADD_SIZE_16BIT,
                       (uint8_t *)&r, sizeof r, 100) == HAL_OK &&
      r.magic == CAL_MAGIC && r.check == checksum(&r)) {
    memcpy(k, r.k, sizeof k);
  }
}
