#ifndef CTRL_IMPORTS_H
#define    CTRL_IMPORTS_H

#include <psptypes.h>

extern s32 sceCtrlSetButtonEmulation(u8 slot, u32 userButtons, u32 kernelButtons, u32 uiMake);

extern s32 sceCtrlSetAnalogEmulation(u8 slot, u8 aX, u8 aY, u32 uiMake);

#endif /* CTRL_IMPORTS_H */