#ifndef DRV_MQ_H
#define DRV_MQ_H

#include "main.h"

void     mq_task(void);       /* goi lien tuc; lay mau moi 100 ms */
uint16_t mq_gas(void);        /* MQ-2,   PA5, ADC 0..4095, trung binh 10 mau */
uint16_t mq_smoke(void);      /* MQ-135, PA4 */

#endif
