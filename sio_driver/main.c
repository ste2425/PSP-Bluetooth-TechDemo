#include <pspdisplay.h>

#include <pspthreadman.h>
#include <pspiofilemgr.h>


#include <glib2d.h>
#include <string.h>

#define MODULE_NAME "test"
#define MAJOR_VER 1
#define MINOR_VER 1

#define MODULE_OK       0
#define MODULE_ERROR    1

SceUID g_uiThreadId = -1;
uint8_t g_running = 1;
#define LOG_PATH "ms0:/SEPLUGINS/debug2.log"
//
// PSP SDK
//
// We are building a kernel mode prx plugin
PSP_MODULE_INFO(MODULE_NAME, PSP_MODULE_USER, MAJOR_VER, MINOR_VER);

// We don't allocate any heap memory, so set this to 0.
PSP_HEAP_SIZE_KB(0);

// We don't need a main thread since we only do basic setup during module start and won't stall module loading.
// This will make us be called from the module loader thread directly, instead of a secondary kernel thread.
PSP_NO_CREATE_MAIN_THREAD();

// We don't need any of the newlib features since we're not calling into stdio or stdlib etc
PSP_DISABLE_NEWLIB();

int write(const char *filename, const char *text) {
    SceUID fd = sceIoOpen(filename, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd < 0) {
        return fd; // error opening file
    }

    int result = sceIoWrite(fd, text, strlen(text));
    sceIoClose(fd);
    
    return result; // return number of bytes written or error code
}

    void DrawRect(float x, float y, float width, float height, g2dColor colour) {
        g2dBeginRects(nullptr); {
            g2dSetColor(colour);
            g2dSetScaleWH(width, height);
            g2dSetCoordXY(x, y);
            g2dAdd();
        }
        g2dEnd();
    }

static
int gui_thread(SceSize args, void *argp)
{
    while( g_running) {
        sceDisplayWaitVblankStart();

    //write(LOG_PATH, "I'm in\n");
        DrawRect(30, 30, 200, 200, G2D_RGBA(255, 255, 255, 255));
    }

    return 0;
}

static
int start_GUI_thread(void)
{
    int result;
    SceUID thid;

    // name, entry, initPriority, stackSize, PspThreadAttributes, SceKernelThreadOptParam
    thid = sceKernelCreateThread(MODULE_NAME "GUIThread", gui_thread, 0x11, 0x800, 0, 0);
    if (thid >= 0) {
        result = sceKernelStartThread(thid, 0, 0);

        g_uiThreadId = thid;
    }
    else {
        result = thid;
    }

    return result;
}

static
int stop_gui_thread(void)
{
    int result = 0;
    SceUID thid = g_uiThreadId;
    g_running = 0;

    if(thid >= 0) {
        // Wait for the main thread to clean up and exit
        result = sceKernelWaitThreadEnd(thid, NULL);
        if(result < 0) {
            result = sceKernelTerminateDeleteThread(thid);
            if(result >= 0) {
                g_uiThreadId = -1;
            }
        }
        else {
            // Thead stopped cleanly, delete it
            result = sceKernelDeleteThread(thid);
            if(result >= 0) {
                g_uiThreadId = -1;
            }
        }
    }

    return result;
}


// Called during module init
int module_startx(SceSize args, void *argp)
{
    ///while(1) {

    write(LOG_PATH, "I'm in\n");
    //}
    start_GUI_thread();
    return MODULE_OK;
}

// Called during module deinit
int module_stop(SceSize args, void *argp)
{
    stop_gui_thread();
    return MODULE_OK;
}

int main(int argc, char* argv[])
{
    write(LOG_PATH, "I'm in\n");
    //}
    start_GUI_thread();
    return MODULE_OK;
}


/**
 * host0:/> Exception - Syscall
Thread ID - 0x0415715D
Th Name   - testGUIThread
Module ID - 0x04133041
Mod Name  - test
EPC       - 0x0880B704
Cause     - 0x90000020
BadVAddr  - 0x5FBF5492
Status    - 0x20088613
Address   - 0x00007704
zr:0x00000000 at:0xDEADBEEF v0:0x00000001 v1:0x0880D024
a0:0x0880C0E0 a1:0x0880D024 a2:0x00000300 a3:0x00000002
t0:0x00000002 t1:0xDEADBEEF t2:0xDEADBEEF t3:0xDEADBEEF
t4:0xDEADBEEF t5:0xDEADBEEF t6:0xDEADBEEF t7:0xDEADBEEF
s0:0x0880CFE8 s1:0x08810000 s2:0x08810000 s3:0x08810000
s4:0xFFFFFFFF s5:0xDEADBEEF s6:0xDEADBEEF s7:0xDEADBEEF
t8:0xDEADBEEF t9:0xDEADBEEF k0:0x0BABFF00 k1:0x00000000
gp:0x08814670 sp:0x0BABFE50 fp:0x0BABFEC0 ra:0x08807464
0x0880B704: 0x03E00008 '....' - jr         $ra
 */