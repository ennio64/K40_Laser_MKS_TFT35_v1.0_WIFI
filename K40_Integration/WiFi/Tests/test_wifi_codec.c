#include "../Core/wifi_protocol.h"
#include "../Firmware/wifi_slip.h"
#include <assert.h>
#include <string.h>
static unsigned calls; static uint8_t got_type; static uint16_t got_len; static uint8_t got[32];
static void cb(uint8_t t,const uint8_t*p,uint16_t n,void*u){(void)u;calls++;got_type=t;got_len=n;if(n)memcpy(got,p,n);}
int main(void){wifi_proto_parser_t p;uint8_t frame[64],slip[64],raw[]={0x00,0xC0,0xDB,0x7F},decoded[16];size_t n,dn;uint8_t payload[]={1,2,0xFC,4};
 wifi_proto_init(&p);n=wifi_proto_encode(WIFI_MSG_NET,payload,sizeof(payload),frame,sizeof(frame));assert(n==9);wifi_proto_feed(&p,frame,2,cb,0);wifi_proto_feed(&p,frame+2,n-2,cb,0);assert(calls==1&&got_type==WIFI_MSG_NET&&got_len==sizeof(payload)&&memcmp(got,payload,sizeof(payload))==0);
 frame[0]=WIFI_PROTO_HEADER;frame[1]=0x55;frame[2]=0xFF;frame[3]=0x7F;frame[4]=WIFI_PROTO_HEADER;frame[5]=WIFI_MSG_WIFI_LIST;frame[6]=0;frame[7]=0;frame[8]=WIFI_PROTO_FOOTER;wifi_proto_feed(&p,frame,9,cb,0);assert(calls==2&&got_type==WIFI_MSG_WIFI_LIST&&got_len==0&&p.frames_bad==1);
 n=wifi_slip_encode(raw,sizeof(raw),slip,sizeof(slip));assert(n>0&&slip[0]==WIFI_SLIP_END&&slip[n-1]==WIFI_SLIP_END);assert(wifi_slip_decode(slip+1,n-2,decoded,sizeof(decoded),&dn)==0);assert(dn==sizeof(raw)&&memcmp(raw,decoded,dn)==0);return 0;}
