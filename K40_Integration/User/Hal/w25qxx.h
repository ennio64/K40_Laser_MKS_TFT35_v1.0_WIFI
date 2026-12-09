#ifndef _W25QXX_H_
#define _W25QXX_H_
#include <stdbool.h>
#include <stdint.h>
#include "sys.h"
#define W25QXX_DUMMY_BYTE 0xFFU
#define W25QXX_SPI_PAGESIZE 256U
#define W25QXX_CAPACITY_BYTES 0x800000UL
uint8_t W25Qxx_SPI_Read_Write_Byte(uint8_t data);
bool W25Qxx_SPI_TransferOK(void);
void W25Qxx_SPI_CS_Set(uint8_t level);
void W25Qxx_Init(void);
bool W25Qxx_WaitForWriteEnd(void);
bool W25Qxx_WritePage(uint8_t *pBuffer, uint32_t WriteAddr, uint16_t NumByteToWrite);
bool W25Qxx_WriteBuffer(uint8_t *pBuffer, uint32_t WriteAddr, uint16_t NumByteToWrite);
bool W25Qxx_ReadBuffer(uint8_t *pBuffer, uint32_t ReadAddr, uint16_t NumByteToRead);
bool W25Qxx_EraseSector(uint32_t SectorAddr);
bool W25Qxx_EraseBlock(uint32_t BlockAddr);
bool W25Qxx_EraseBulk(void);
uint32_t W25Qxx_ReadID(void);
#endif
