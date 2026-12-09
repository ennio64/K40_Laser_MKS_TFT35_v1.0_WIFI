#ifndef K40_WIFI_PROTOCOL_H
#define K40_WIFI_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define WIFI_PROTO_HEADER 0xA5u
#define WIFI_PROTO_FOOTER 0xFCu
#define WIFI_PROTO_MAX_PAYLOAD 1019u
#define WIFI_PROTO_OVERHEAD 5u
typedef enum { WIFI_MSG_NET=0x00, WIFI_MSG_GCODE=0x01, WIFI_MSG_FILE_FIRST=0x02, WIFI_MSG_FILE_FRAGMENT=0x03, WIFI_MSG_WIFI_LIST=0x04 } wifi_msg_type_t;
typedef void (*wifi_frame_cb_t)(uint8_t type, const uint8_t *payload, uint16_t length, void *user);
typedef struct { uint8_t state, type; uint16_t length, used; uint8_t payload[WIFI_PROTO_MAX_PAYLOAD]; uint32_t frames_ok, frames_bad, bytes_discarded; } wifi_proto_parser_t;
void wifi_proto_init(wifi_proto_parser_t *p);
void wifi_proto_reset(wifi_proto_parser_t *p);
void wifi_proto_feed(wifi_proto_parser_t *p, const uint8_t *data, size_t size, wifi_frame_cb_t cb, void *user);
/* Returns encoded byte count, or 0 for invalid arguments/capacity. */
size_t wifi_proto_encode(uint8_t type, const uint8_t *payload, uint16_t length, uint8_t *out, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
