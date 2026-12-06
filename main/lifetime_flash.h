#pragma once
/* Where the lifetime log lives: the unused end of the 16 MB flash (on the device) or a
   file (in the simulator). See skyframe_lifetime.h for the layout inside it. */
#include <stdbool.h>
#include "skyframe_lifetime.h"

/* False if the region isn't available (the log then lives in RAM only and is lost at a
   restart). */
bool lifetime_flash_get(sf_life_flash_t *out);
