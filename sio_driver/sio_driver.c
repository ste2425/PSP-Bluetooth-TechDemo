#include <pspintrman_kernel.h>
#include <pspintrman.h>
#include <pspsyscon.h>
#include <pspiofilemgr.h>
#include <pspctrl.h>
#include <string.h>

/// Checks whether a result code indicates success.
#define R_SUCCEEDED(res) ((res) >= 0)
/// Checks whether a result code indicates failure.
#define R_FAILED(res)    ((res) < 0)

#include "systemctrl.h"
#include "btCtr.h"
#include "mutex.h"

PSP_MODULE_INFO("sio_driver", PSP_MODULE_KERNEL, 1, 2);
PSP_NO_CREATE_MAIN_THREAD();


//
// psp-uart-library 
// (c) 2016 DavisDev
// (c) 2021 OP-DITTO Team
// 
// psp-uart-library is licensed under a
// Creative Commons Attribution-ShareAlike 4.0 International License.
// 
// You should have received a copy of the license along with this
// work. If not, see <http://creativecommons.org/licenses/by-sa/4.0/>.
//
// psp-uart-library is a fork of SioDriver by DavisDev, the original
// repository can be found here:
// https://github.com/DavisDev/SioDriver
//
// Original additional credits for SioDriver:
// Tyranid's - Sio based on psplink
// forum.ps2dev.org - More info over that port
// Jean - Initial driver sio
//


//
// Memory addresses for the UART controller
//
#define PSP_UART4_DIV1 				0xBE500024
#define PSP_UART4_DIV2 				0xBE500028
#define PSP_UART4_CTRL 				0xBE50002C
#define PSP_UART4_FIFO 				0xBE500000
#define PSP_UART4_STAT 				0xBE500018

#define PSP_UART_INTR_ADDR			0xBE500040
#define PSP_UART_INTR_CLR_ADDR 		0xBE500044

#define PSP_UART_TXFULL  			0x20
#define PSP_UART_RXEMPTY 			0x10
#define PSP_UART_CLK   				96000000

#define SIO_CHAR_RECV_EVENT  		0x01
#define SERIAL_BUFFER_SIZE 			20				// Unlikely to require a larger buffer, PSP is limited to 4800 bytes per second anyway

#define PSP_KERNEL_MODULE_NAME          "sceKernelLibrary"

static SceUID sio_eventflag 		= -1;
uint8_t connected = 4;
static BTCtr liveControllers[2];
static SceUID command_mtx = 0;

//
// Stubs for sio.c
// 
void 	sceHprmEnd(void);
void 	sceHprmReset(void);
void 	sceHprmInit(void);
void 	sceSysregUartIoEnable(int);

static void waitForKernel()
{
    /* Wait for the kernel to boot */
    while (sceKernelFindModuleByName(PSP_KERNEL_MODULE_NAME) == NULL)
    {        
        sceKernelDelayThread(10000); /* wait 10 milliseconds */
    }
}

void *hooked_readbuffer_func;

uint32_t migrate_dpad(int buttons, uint8_t dpad)
{
    if (dpad & BT_DPAD_UP) buttons |= PSP_CTRL_UP;  // up
    if (dpad & BT_DPAD_DOWN) buttons |= PSP_CTRL_DOWN;  // down
    if (dpad & BT_DPAD_LEFT) buttons |= PSP_CTRL_LEFT;  // left
    if (dpad & BT_DPAD_RIGHT) buttons |= PSP_CTRL_RIGHT;  // right

    return buttons;
}

int write(const char *filename, const char *text) {
    SceUID fd = sceIoOpen(filename, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) {
        return fd; // error opening file
    }

    int result = sceIoWrite(fd, text, strlen(text));
    sceIoClose(fd);
    
    return result; // return number of bytes written or error code
}

s32 sceCtrlReadBufferPositive_patch(SceCtrlData *data, u8 nBufs)
{

    write("ms0:/PSP/SYSTEM/ctrlHook.log", "PATCHING.\n");
    int k1 = pspSdkSetK1(0);

    // create a function ptr to sceCtrlReadBufferPositive() to fill the buttons normally
    s32 (*hooked_readbuffer_func)(SceCtrlData*, u8) = (s32 (*)(SceCtrlData*, u8))sctrlHENFindFunction("sceController_Service", "sceCtrl", 0x1F803938);
    hooked_readbuffer_func(data, nBufs);

    if (liveControllers[0].connected == true) {

        write("ms0:/PSP/SYSTEM/ctrlHook.log", "CONNTECTED.\n");
        data->Buttons = migrate_dpad(data->Buttons, liveControllers[0].dpad );
        //data->Buttons |= PSP_CTRL_RIGHT;
    } else {

        write("ms0:/PSP/SYSTEM/ctrlHook.log", "NOT CONNECTED.\n");
    }
    //data->Lx = xAxisL;
    //data->Ly = yAxisL;

    //data->Rsrv[0] = xAxisR;
    //data->Rsrv[1] = yAxisR;

    pspSdkSetK1(k1);
    return 0;
}

//
// Ring Buffer struct
//
typedef struct
{
	unsigned char 			buffer[SERIAL_BUFFER_SIZE];		// Transmitted data
	volatile unsigned int 	head;							// The HEAD of the ringbuffer
	volatile unsigned int 	tail;							// The TAIL of the ringbuffer
} ringbuffer_t;

// Create the dummy ring buffer
ringbuffer_t rx_buffer = { { 0 }, 0, 0 };

//
// store_char(c, buffer)
// Insert data into the ringbuffer
//
void store_char(unsigned char c, ringbuffer_t *buffer)
{
	// helps prevent writing into the tail and causing a buffer overflow
	int i = (unsigned int)(buffer->head + 1) % SERIAL_BUFFER_SIZE;

	if (i != buffer->tail) {
		buffer->buffer[buffer->head] = c;
		buffer->head = i;
	}
}

//
// intr_handler(arg)
// Callback thread for the SIO
//
int intr_handler(void* arg)
{
	// Disable interupts to avoid complication
	sceKernelDisableIntr(PSP_HPREMOTE_INT);

	// Clear the interupt state
	u32 stat = _lw(PSP_UART_INTR_ADDR);
	_sw(stat, PSP_UART_INTR_CLR_ADDR);

	// Our transmitter is not empty, store into the ring buffer and set our event flag
	if (!(_lw(PSP_UART4_STAT) & PSP_UART_RXEMPTY)) {
		store_char(_lw(PSP_UART4_FIFO), &rx_buffer);
		sceKernelSetEventFlag(sio_eventflag, SIO_CHAR_RECV_EVENT);
	}

	// Enable interupts again
	sceKernelEnableIntr(PSP_HPREMOTE_INT);

	return -1;
}

//
// _pspUARTInit()
// Handles enabling the UART transmitter and sets up HPRM
//
void _pspUARTInit(void)
{
	sceHprmReset();
	sceHprmEnd();
	sceSysregUartIoEnable(4);
	sceSysregUartIoEnable(1);
}

//
// pspUARTSetBaud(baud)
// Sets the BUAD (bytes per second) for the transmitter
//
void pspUARTSetBaud(int baud)
{
	// low, high bits
	int div1, div2;

	div1 = PSP_UART_CLK / baud;
	div2 = div1 & 0x3F;
	div1 >>= 6;

	_sw(div1, PSP_UART4_DIV1);
	_sw(div2, PSP_UART4_DIV2);
	_sw(0x60, PSP_UART4_CTRL);
}

//
// pspUARTInit(baud)
// User-executed intitalization function
//
void pspUARTInit(int baud)
{
	unsigned int k1 = pspSdkSetK1(0);
	_pspUARTInit();
	sio_eventflag = sceKernelCreateEventFlag("SioShellEvent", 0, 0, 0);

	sceKernelRegisterIntrHandler(PSP_HPREMOTE_INT, 1, intr_handler, NULL, NULL);
	sceKernelEnableIntr(PSP_HPREMOTE_INT);
	sceKernelDelayThread(2000000);
	pspUARTSetBaud(baud);
	pspSdkSetK1(k1); 
}

//
// pspUARTTerminate
// Terminate the UART I/O
//
void pspUARTTerminate()
{
	unsigned int k1 = pspSdkSetK1(0);
	sceSysconCtrlHRPower(0);
	sceKernelDeleteEventFlag(sio_eventflag);
	sceKernelReleaseIntrHandler(PSP_HPREMOTE_INT);
	sceKernelDisableIntr(PSP_HPREMOTE_INT);
	sceHprmReset();
	sceHprmInit();
	pspSdkSetK1(k1);
}

//
// pspUARTAvailable
// Checks if the ringbuffer is empty, returns > 0 if not
//
int pspUARTAvailable(void)
{
	return (unsigned int)(SERIAL_BUFFER_SIZE + rx_buffer.head - rx_buffer.tail) % SERIAL_BUFFER_SIZE;
}

//
// pspUARTRead
// Returns char inside of ringbuffer, if not empty
//
int pspUARTRead(void)
{
	// empty buffer
	if (rx_buffer.head == rx_buffer.tail) {
		return -1;
	} else {
		unsigned char c = rx_buffer.buffer[rx_buffer.tail];
		rx_buffer.tail = (unsigned int)(rx_buffer.tail + 1) % SERIAL_BUFFER_SIZE;
		return c;
	}
}

//
// pspUARTWrite(ch)
// Writes a character to transmit to the UART chip,
// should be threaded.
//
void pspUARTWrite(int ch)
{
	while(_lw(PSP_UART4_STAT) & PSP_UART_TXFULL);	
	_sw(ch, PSP_UART4_FIFO);
}

//
// pspUARTWriteBuffer(data, len)
// Writes a buffer 1 character at a time using pspUARTWrite()
//
void pspUARTWriteBuffer(const char *data, int len)
{
	unsigned int k1 = pspSdkSetK1(0);

	for (int i = 0; i < len; i++) {
		pspUARTWrite(data[i]);
	}

	pspSdkSetK1(k1);
}

//
// pspUARTPrint(str)
// Write buffer and automatically determine length
//
void pspUARTPrint(const char *str)
{
	unsigned int k1 = pspSdkSetK1(0); 

	while (*str){
		pspUARTWrite(*str);
		str++;
	}

	pspSdkSetK1(k1); 
}


//
// pspUARTWaitForData(timeout)
// Waits for data to be recieved, upto a provided timeout
//
void pspUARTWaitForData(unsigned int timeout)
{
   unsigned int k1 = pspSdkSetK1(0);
	u32 result;
 
	sceKernelWaitEventFlag(sio_eventflag, SIO_CHAR_RECV_EVENT, PSP_EVENT_WAITOR|PSP_EVENT_WAITCLEAR, &result, &timeout); //timeout could be null=forever

	pspSdkSetK1(k1);
}

//
// pspUARTResetRingBuffer()
// Resets the head and tail positions of the ring buffer.
//
void pspUARTResetRingBuffer() 
{
	sceKernelDisableIntr(PSP_HPREMOTE_INT);
	rx_buffer.head = 0;
	rx_buffer.tail = 0;
	sceKernelEnableIntr(PSP_HPREMOTE_INT);
}


// -- TEST SIO STUFF


    bool isKnownError(uint8_t status, uint8_t* errorCodes, uint8_t errorCodesSize) {
        if (errorCodes == nullptr || errorCodesSize == 0) {
            return false;
        }
        for (uint8_t i = 0; i < errorCodesSize; ++i) {
            if (status == errorCodes[i]) {
                return true;
            }
        }
        return false;
    }
    uint8_t sendCommand(
        uint8_t command, 
        uint8_t* commandArguments, 
        uint8_t commandArgumentsSize, 
        uint8_t successResponseCode, 
        uint8_t* knownErrorResponseCodes,
        uint8_t knownErrorResponseCodeSize,
        int* responseBuffer, 
        int responseSize
    ) {
        sceKernelLockMutex(command_mtx, 1, nullptr);

        // TODO figure out why this delay is needed
        sceKernelDelayThread(6000);

        // send command and any command arguments
        pspUARTWrite(command);

        if (commandArguments != nullptr && commandArgumentsSize != 0) {
            for (size_t i = 0; i < commandArgumentsSize; ++i) {
                pspUARTWrite(commandArguments[i]);
            }
        }

        sceKernelDelayThread(6000);
        int tries = 0;

        // wait for success response code
        int status = pspUARTRead();

        while (status != successResponseCode &&
            !isKnownError(status, knownErrorResponseCodes, knownErrorResponseCodeSize) &&
               tries < 20) 
        {
            sceKernelDelayThread(6000);
            status = pspUARTRead();
            tries++;
        }

        if (status != successResponseCode) {
            pspUARTResetRingBuffer();

            sceKernelUnlockMutex(command_mtx, 1);
            return status;
        }

        // This comand has no extra response data
        if (responseBuffer == nullptr || responseSize == 0) {
            sceKernelUnlockMutex(command_mtx, 1);
            return status;
        }

        // wait for enough data to have been recieved
        int recievedDataCount = pspUARTAvailable();
        tries = 0;

        while (recievedDataCount < responseSize && tries < 20) 
        {
            sceKernelDelayThread(20000);
            //pspUARTWaitForData(20000);
            recievedDataCount = pspUARTAvailable();
            tries++;
        }

        if (tries >= 20 && recievedDataCount < responseSize) {
            pspUARTResetRingBuffer();
            sceKernelUnlockMutex(command_mtx, 1);
            return 0xFF;
        }

        // Read recieved data from SIO buffer
        for (int i = 0; i < responseSize; ++i) {
            responseBuffer[i] = pspUARTRead();
        }

        sceKernelUnlockMutex(command_mtx, 1);
        return status;
    }



    uint8_t ping() {
        uint8_t response = sendCommand(
            0x02,
            nullptr, 0,
            0x10,
            nullptr, 0,
            nullptr, 0
        ); 

        return response == 0x10;
    }

	uint8_t pspUARTConnected() {

		return connected;
	}

int main_thread(SceSize args, void *argp)
{ 
    // dont do anything until we can confirm all modules are loaded
    waitForKernel();    

    // enable analog sampling in the kernel
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);   

    // grab readbufferpositive from the NID
    hooked_readbuffer_func = (void *)sctrlHENFindFunction("sceController_Service", "sceCtrl", 0x1F803938); 

    // patch it
    sctrlHENPatchSyscall(hooked_readbuffer_func, sceCtrlReadBufferPositive_patch);
 
    write("ms0:/PSP/SYSTEM/ctrlHook.log", "MAIN LOADED.\n");
    return 0;
}

void loadControllerData(uint8_t controllerIndex) {    

    int responseBuffer[9] = {0};
    uint8_t responseBufferSize = 9;
    uint8_t commandArgs[1] = {controllerIndex};

    uint8_t response = sendCommand(
        COMMAND_LOADCONTROLLERDATA,
        commandArgs, 1,
        RESPONSE_CONTROLLERDATA_OK,
        (uint8_t[]){RESPONSE_CONTROLLER_NOT_FOUND, RESPONSE_DATA_NOT_RECIEVED}, 2,
        responseBuffer, responseBufferSize
    );

    if (response == RESPONSE_CONTROLLERDATA_OK) {
        liveControllers[controllerIndex].connected = true;
        liveControllers[controllerIndex].index = controllerIndex;
        liveControllers[controllerIndex].analogRX = responseBuffer[0];
        liveControllers[controllerIndex].analogRY = responseBuffer[1];
        liveControllers[controllerIndex].analogLX = responseBuffer[2];
        liveControllers[controllerIndex].analogLY = responseBuffer[3];
        liveControllers[controllerIndex].dpad = responseBuffer[4];
        liveControllers[controllerIndex].buttons = responseBuffer[5] << 8;
        liveControllers[controllerIndex].buttons |= responseBuffer[6];
        liveControllers[controllerIndex].miscButtons = responseBuffer[7] << 8;
        liveControllers[controllerIndex].miscButtons |= responseBuffer[8];

        return;
    }

    liveControllers[controllerIndex].connected = false;
}   

int SIO_thread(SceSize args, void *argp)
{ 
    write("ms0:/PSP/SYSTEM/ctrlHook.log", "SIO LOADED.\n");
    pspUARTInit(115200);

	while(1) {

        sceKernelDelayThread(6000);

        loadControllerData(0);
	}

	return 0;
}

int module_start(SceSize args, void *argp) {
    write("ms0:/PSP/SYSTEM/ctrlHook.log", "Running.\n");
    command_mtx = sceKernelCreateMutex("serial_command_mutex", PSP_MUTEX_ATTR_FIFO, 0, nullptr);
    
    SceUID thid;

    thid = sceKernelCreateThread("thread", main_thread, 0x18, 0x500, 0, NULL);
    if (thid >= 0) {
        sceKernelStartThread(thid, args, argp);
    }
    
    SceUID ioThid;

    ioThid = sceKernelCreateThread("IOthread", SIO_thread, 0x18, 0x500, 0, NULL);
    if (ioThid >= 0) {
        sceKernelStartThread(ioThid, args, argp);
    }

	return 0;
}

int module_stop(void) {
    SceUID thid;   
    pspSdkReferThreadStatusByName("thread", &thid, NULL);
    
    sceKernelTerminateThread(thid);

    SceUID ioThid;   
    pspSdkReferThreadStatusByName("IOthread", &ioThid, NULL);
    
    sceKernelTerminateThread(ioThid);

    sceKernelDeleteMutex(command_mtx);

    pspUARTTerminate();
	return 0;
}
