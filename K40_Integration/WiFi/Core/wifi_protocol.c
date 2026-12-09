#include "wifi_protocol.h"
#include <string.h>
enum { P_WAIT_A5=0, P_TYPE, P_LEN_LO, P_LEN_HI, P_DATA, P_FOOTER };
void wifi_proto_init(wifi_proto_parser_t *p) { if (p) memset(p,0,sizeof(*p)); }
void wifi_proto_reset(wifi_proto_parser_t *p) { if (p) { p->state=P_WAIT_A5; p->type=0; p->length=0; p->used=0; } }
void wifi_proto_feed(wifi_proto_parser_t *p,const uint8_t *d,size_t n,wifi_frame_cb_t cb,void *u) {
 size_t i; uint8_t b; if(!p||(!d&&n)) return;
 for(i=0;i<n;i++){ b=d[i]; switch(p->state){
 case P_WAIT_A5: if(b==WIFI_PROTO_HEADER)p->state=P_TYPE; else p->bytes_discarded++; break;
 case P_TYPE: p->type=b;p->state=P_LEN_LO;break;
 case P_LEN_LO: p->length=b;p->state=P_LEN_HI;break;
 case P_LEN_HI: p->length|=(uint16_t)((uint16_t)b<<8);p->used=0; if(p->length>WIFI_PROTO_MAX_PAYLOAD){p->frames_bad++;wifi_proto_reset(p);} else p->state=p->length?P_DATA:P_FOOTER;break;
 case P_DATA: p->payload[p->used++]=b;if(p->used==p->length)p->state=P_FOOTER;break;
 case P_FOOTER: if(b==WIFI_PROTO_FOOTER){p->frames_ok++;if(cb)cb(p->type,p->payload,p->length,u);wifi_proto_reset(p);} else {p->frames_bad++;wifi_proto_reset(p);if(b==WIFI_PROTO_HEADER)p->state=P_TYPE;else p->bytes_discarded++;}break;
 default: wifi_proto_reset(p);break;
 }}
}
size_t wifi_proto_encode(uint8_t t,const uint8_t *p,uint16_t n,uint8_t *o,size_t cap){size_t need=(size_t)n+WIFI_PROTO_OVERHEAD;if(!o||(!p&&n)||n>WIFI_PROTO_MAX_PAYLOAD||cap<need)return 0;o[0]=WIFI_PROTO_HEADER;o[1]=t;o[2]=(uint8_t)n;o[3]=(uint8_t)(n>>8);if(n)memcpy(o+4,p,n);o[4+n]=WIFI_PROTO_FOOTER;return need;}
