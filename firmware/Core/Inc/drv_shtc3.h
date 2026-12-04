#ifndef DRV_SHTC3_H
#define DRV_SHTC3_H

#include "main.h"

typedef struct {
  int16_t  temp_x10;    /* 285 = 28,5 do C */
  int16_t  humi_x10;
  uint32_t ok_count;    /* tang deu moi 2 s la doc tot */
  uint32_t err_count;
} shtc3_data_t;

extern shtc3_data_t shtc3;

void shtc3_task(void);  /* goi lien tuc; doc cam bien moi 2 s, khong dung cho */

#endif
