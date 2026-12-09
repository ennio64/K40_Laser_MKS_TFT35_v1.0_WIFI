#ifndef _BOOT_H_
#define _BOOT_H_

#include <stdbool.h>
#include "k40_mks_compat.h"

#define BMP		(1<<1)
#define GCODE	(1<<3)

#define BMP_ROOT_DIR "1:/TFT35/bmp"
#define GCODE_ROOT_DIR "1:/TFT35/gcode"


typedef union
{
	u16 color;
	struct{
	u16  b:5;
	u16  g:6;
	u16  r:5;
 }RGB;
}K40_BOOT_COLOR;

bool scanUpdates(void);
bool bmpDecode(char *bmp, u32 addr);

#endif 
