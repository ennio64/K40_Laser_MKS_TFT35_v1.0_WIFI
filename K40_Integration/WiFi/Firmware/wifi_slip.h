#ifndef K40_WIFI_SLIP_H
#define K40_WIFI_SLIP_H
#include <stddef.h>
#include <stdint.h>
#define WIFI_SLIP_END 0xC0u
#define WIFI_SLIP_ESC 0xDBu
#define WIFI_SLIP_ESC_END 0xDCu
#define WIFI_SLIP_ESC_ESC 0xDDu
size_t wifi_slip_encode(const uint8_t *src,size_t len,uint8_t *dst,size_t cap);
/* Decoder consumes a single SLIP packet body (without END delimiters). */
int wifi_slip_decode(const uint8_t *src,size_t len,uint8_t *dst,size_t cap,size_t *decoded);
#endif
