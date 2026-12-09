#include "myfatfs.h"
#include "fatfs.h"

static FATFS updateFileSystem;
/* f_mount() replaces the registered FATFS object and invalidates every open
 * FIL on that volume. Several features call mountSDCard() as an availability
 * check, including Material Test while its diagnostic log is already open.
 * Keep the volume mounted instead of remounting it on every call. A failed
 * first mount is not cached, so a later call can retry after the card is ready. */
static bool sdCardMounted = false;

bool mountSDCard(void)
{
  if(sdCardMounted)
    return true;

  if(f_mount(&updateFileSystem, (const TCHAR *)SD_Path, 1) != FR_OK)
  {
    sdCardMounted = false;
    return false;
  }

  sdCardMounted = true;
  return true;
}
