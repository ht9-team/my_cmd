#pragma once
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

enum MyCmdTool { MYCMD_PLINK, MYCMD_PSCP, MYCMD_PSFTP };
/* Run once per process. A PuTTY front end can call exit() directly. */
void mycmd_configure(enum MyCmdTool tool);
int mycmd_putty(enum MyCmdTool tool, wchar_t *command);

#ifdef __cplusplus
}
#endif
