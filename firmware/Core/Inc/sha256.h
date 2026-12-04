#ifndef SHA256_H
#define SHA256_H

#include <stdint.h>

/* SHA-256 cho chuoi ngan (toi da 55 byte = 1 khoi), du de bam salt + ma cua */
void sha256_short(const void *data, uint8_t len, uint8_t out[32]);

#endif
