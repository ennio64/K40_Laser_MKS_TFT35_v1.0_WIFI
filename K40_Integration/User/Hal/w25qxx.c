/* MKS TFT35 V1.0 SPI1 adapter: shared bus, separate W25Q64/ADS7843 CS.
 * MKS startup owns SPI1 and DMA initialization; never reconfigure SPI here. */
#include "w25qxx.h"
#include <string.h>

/* MKS TFT35 V1.0 pin mapping: W25Q64 PB9, ADS7843 PC4. */
#define K40_FLASH_CS_HIGH() do { PCout(4) = 1U; PBout(9) = 1U; } while(0)
extern uint32_t SPI_FLASH_ReadID(void);
extern uint8_t SPI_FLASH_SendByte(uint8_t byte);
extern void SPI_FLASH_WaitForWriteEnd(void);
extern void SPI_FLASH_BufferRead(uint8_t *buffer, uint32_t address, uint16_t length);
extern void SPI_FLASH_BufferWrite(uint8_t *buffer, uint32_t address, uint16_t length);
extern void SPI_FLASH_SectorErase(uint32_t address);
static bool k40MksFlashReady;
static void k40FlashDeselectTouch(void) { K40_FLASH_CS_HIGH(); }
void W25Qxx_Init(void) { uint32_t id; k40FlashDeselectTouch(); id=SPI_FLASH_ReadID(); k40MksFlashReady=(id==0xEF4017UL || id==0xEF4016UL); }
uint8_t W25Qxx_SPI_Read_Write_Byte(uint8_t data) { k40FlashDeselectTouch(); return SPI_FLASH_SendByte(data); }
bool W25Qxx_SPI_TransferOK(void) { return k40MksFlashReady; }
void W25Qxx_SPI_CS_Set(uint8_t level) { if(level==0U) { PCout(4)=1U; PBout(9)=0U; } else PBout(9)=1U; }
bool W25Qxx_WaitForWriteEnd(void) { if(!k40MksFlashReady) return false; k40FlashDeselectTouch(); SPI_FLASH_WaitForWriteEnd(); return true; }
bool W25Qxx_ReadBuffer(uint8_t *buffer,uint32_t address,uint16_t length) {
 if(!k40MksFlashReady || (buffer==NULL && length!=0U) || address>=W25QXX_CAPACITY_BYTES || (uint32_t)length>W25QXX_CAPACITY_BYTES-address) return false;
 while(length) { uint16_t n=length>4096U?4096U:length; k40FlashDeselectTouch(); SPI_FLASH_BufferRead(buffer,address,n); buffer+=n; address+=n; length=(uint16_t)(length-n); } return true; }
bool W25Qxx_WritePage(uint8_t *buffer,uint32_t address,uint16_t length) {
 uint8_t verify[W25QXX_SPI_PAGESIZE];
 if(!k40MksFlashReady || buffer==NULL || length==0U || length>W25QXX_SPI_PAGESIZE || (address%W25QXX_SPI_PAGESIZE)+length>W25QXX_SPI_PAGESIZE || address>=W25QXX_CAPACITY_BYTES || (uint32_t)length>W25QXX_CAPACITY_BYTES-address) return false;
 k40FlashDeselectTouch(); SPI_FLASH_BufferWrite(buffer,address,length); if(!W25Qxx_WaitForWriteEnd()) return false; k40FlashDeselectTouch(); SPI_FLASH_BufferRead(verify,address,length); return memcmp(buffer,verify,length)==0; }
bool W25Qxx_WriteBuffer(uint8_t *buffer,uint32_t address,uint16_t length) {
 uint16_t remaining=length; if(!k40MksFlashReady || (buffer==NULL && length!=0U) || address>=W25QXX_CAPACITY_BYTES || (uint32_t)length>W25QXX_CAPACITY_BYTES-address) return false;
 while(remaining) { uint16_t room=(uint16_t)(W25QXX_SPI_PAGESIZE-(address%W25QXX_SPI_PAGESIZE)); uint16_t n=remaining<room?remaining:room; if(!W25Qxx_WritePage(buffer,address,n)) return false; buffer+=n; address+=n; remaining=(uint16_t)(remaining-n); } return true; }
bool W25Qxx_EraseSector(uint32_t address) { if(!k40MksFlashReady || (address&0xFFFUL)!=0U || address>=W25QXX_CAPACITY_BYTES) return false; k40FlashDeselectTouch(); SPI_FLASH_SectorErase(address); return W25Qxx_WaitForWriteEnd(); }
bool W25Qxx_EraseBlock(uint32_t address) { uint32_t off; if((address&0xFFFFUL)!=0U || address>W25QXX_CAPACITY_BYTES-0x10000UL) return false; for(off=0;off<0x10000UL;off+=0x1000UL) if(!W25Qxx_EraseSector(address+off)) return false; return true; }
/* Bulk erase intentionally disabled: it would destroy assets and settings. */
bool W25Qxx_EraseBulk(void) { return false; }
uint32_t W25Qxx_ReadID(void) { uint32_t id; k40FlashDeselectTouch(); id=SPI_FLASH_ReadID(); k40MksFlashReady=(id==0xEF4017UL || id==0xEF4016UL); return id; }
