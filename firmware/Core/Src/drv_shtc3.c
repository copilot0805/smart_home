/* SHTC3 RS485, Modbus RTU 4800 8N1, dia chi 1, USART3 (ngat), PA15 = chon phat/thu */
#include "drv_shtc3.h"

extern UART_HandleTypeDef huart3;

shtc3_data_t shtc3;

static uint8_t req[8];
static uint8_t rx[9];
static volatile uint8_t tx_done;

static uint16_t modbus_crc(const uint8_t *d, uint8_t len)
{
  uint16_t crc = 0xFFFF;

  for (int i = 0; i < len; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++)
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
  }
  return crc;
}

static void rs485_tx(uint8_t on)
{
  HAL_GPIO_WritePin(RS485_EN_GPIO_Port, RS485_EN_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* HAL goi khi byte cuoi da ra khoi chan TX: chuyen sang nghe ngay.
   Neu sau nay module khac cung can callback nay thi gop vao day. */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance != USART3) return;
  rs485_tx(0);
  __HAL_UART_CLEAR_OREFLAG(huart);
  HAL_UART_Receive_IT(huart, rx, sizeof rx);
  tx_done = 1;
}

static uint8_t parse(void)
{
  if (rx[0] != 0x01 || rx[1] != 0x03 || rx[2] != 0x04) return 0;
  if (modbus_crc(rx, 7) != (uint16_t)(rx[7] | (rx[8] << 8))) return 0;

  shtc3.humi_x10 = (int16_t)((rx[3] << 8) | rx[4]);   /* do am truoc */
  shtc3.temp_x10 = (int16_t)((rx[5] << 8) | rx[6]);
  return 1;
}

void shtc3_task(void)
{
  static uint32_t t;
  static uint8_t busy;
  uint32_t now = HAL_GetTick();

  if (!busy) {
    if (now - t < 2000) return;
    t = now;

    req[0] = 0x01; req[1] = 0x03; req[2] = 0x00; req[3] = 0x00; req[4] = 0x00; req[5] = 0x02;
    uint16_t crc = modbus_crc(req, 6);
    req[6] = (uint8_t)(crc & 0xFF);
    req[7] = (uint8_t)(crc >> 8);

    HAL_UART_Abort(&huart3);
    tx_done = 0;
    rs485_tx(1);
    if (HAL_UART_Transmit_IT(&huart3, req, sizeof req) == HAL_OK) {
      busy = 1;
    } else {
      rs485_tx(0);
      shtc3.err_count++;
    }
    return;
  }

  if (tx_done && huart3.RxState == HAL_UART_STATE_READY) {
    if (huart3.RxXferCount == 0 && parse()) shtc3.ok_count++;
    else shtc3.err_count++;
    busy = 0;
  } else if (now - t > 500) {                 /* cam bien khong tra loi */
    HAL_UART_Abort(&huart3);
    rs485_tx(0);
    shtc3.err_count++;
    busy = 0;
  }
}
