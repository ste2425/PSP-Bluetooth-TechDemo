#include "btCtr.h"
#include "mutex.h"
#include "psp_uart.h"
#include "systemctrl.h"
#include <string.h>
#include <stdio.h>

#define BTCTR_CONTROLLER_COUNT 1
#define LOG_PATH "ms0:/SEPLUGINS/debug.log"

#define PSP_UART4_FIFO 				0xBE500000
#define PSP_UART_RXEMPTY 			0x10
#define PSP_UART4_STAT 				0xBE500018
//
// Globals
//
static BTCtr liveControllers[BTCTR_CONTROLLER_COUNT];
static SceUID command_mtx = 0;

//
// Hoists
//
uint8_t sendCommand(
    uint8_t command, 
    uint8_t* commandArguments, 
    uint8_t commandArgumentsSize, 
    uint8_t successResponseCode, 
    uint8_t* knownErrorResponseCodes,
    uint8_t knownErrorResponseCodeSize,
    int* responseBuffer, 
    int responseSize
);
void loadControllerData(uint8_t controllerIndex);
int write(const char *filename, const char *text);

int	snprintf (char *__restrict, size_t, const char *__restrict, ...)
               _ATTRIBUTE ((__format__ (__printf__, 3, 4)));

void removeLog(const char *filename) {
    sceIoRemove(filename);
}

void BTCtrSetup() {
    removeLog(LOG_PATH);
    command_mtx = sceKernelCreateMutex("serial_command_mutex", PSP_MUTEX_ATTR_FIFO, 0, nullptr);
    pspUARTInit(57600);
}

void BTCtrTerminate() {
    sceKernelDeleteMutex(command_mtx);
    pspUARTTerminate();
}

void BTCtrUpdate() {
    for (uint8_t i = 0; i < BTCTR_CONTROLLER_COUNT; ++i) {
        loadControllerData(i);
    }
}

BTCtr BTCtrGetControllerState(uint8_t controllerIndex) {
    return liveControllers[controllerIndex];
}

uint8_t BTCtrPing() {
    uint8_t response = sendCommand(
        COMMAND_PING,
        nullptr, 0,
        RESPONSE_PING,
        nullptr, 0,
        nullptr, 0
    ); 

    return response == RESPONSE_PING;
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
        char bufx[64];
        sprintf(bufx, "Sending Command: %d\n", command); // no bounds check — avoid if possible
        write(LOG_PATH, bufx);
    pspUARTResetRingBuffer();

    // TODO figure out why this delay is needed
    sceKernelDelayThread(6000);

    // send command and any command arguments
    pspUARTWrite(command);

    if (commandArguments != nullptr && commandArgumentsSize != 0) {
        for (size_t i = 0; i < commandArgumentsSize; ++i) {
            char buf[64];
            sprintf(buf, "Sending Extra Data: %d\n", commandArguments[i]); // no bounds check — avoid if possible
            write(LOG_PATH, buf);
            pspUARTWrite(commandArguments[i]);
        }
    }

    sceKernelDelayThread(6000);
    int tries = 0;

    // wait for success response code
    int status = pspUARTRead();

    /*while (//status != successResponseCode &&
        //!isKnownError(status, knownErrorResponseCodes, knownErrorResponseCodeSize) &&
            tries < 20) 
    {
        sceKernelDelayThread(6000);
        status = pspUARTRead();
        tries++;
    }*/
        char buf[64];
        sprintf(buf, "Got Status Code: %d\n", status); // no bounds check — avoid if possible
        write(LOG_PATH, buf);
    if (status != successResponseCode) {
        char buf[64];
        sprintf(buf, "Response Status Code Expected: %d\n", successResponseCode); // no bounds check — avoid if possible
        write(LOG_PATH, buf);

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

    if (recievedDataCount < responseSize) {
        char buf[67];
        sprintf(buf, "Not got enough data, recieved: %d, Expected: %d\n",recievedDataCount, responseSize); // no bounds check — avoid if possible
        write(LOG_PATH, buf);

        for (int i = 0; i < responseSize; ++i) {
            sprintf(buf, "got, %d", pspUARTRead()); // no bounds check — avoid if possible
            write(LOG_PATH, buf);
        }

        return 0xFF;
    }

   /* while (recievedDataCount < responseSize && tries < 20) 
    {
        char buf[67];
        sprintf(buf, "Not got enough data, recieved: %d, Expected: %d\n",recievedDataCount, responseSize); // no bounds check — avoid if possible
        write(LOG_PATH, buf);
        sceKernelDelayThread(20000);
        //pspUARTWaitForData(20000);
        recievedDataCount = pspUARTAvailable();
        tries++;
    }

    if (tries >= 20 && recievedDataCount < responseSize) {

            char buf[67];
        // Read recieved data from SIO buffer
        for (int i = 0; i < responseSize; ++i) {
            sprintf(buf, "got, %d", pspUARTRead()); // no bounds check — avoid if possible
            write(LOG_PATH, buf);
        }

        write(LOG_PATH, "\nNot got any extra data\n");

        sceKernelUnlockMutex(command_mtx, 1);
        return 0xFF;
    }*/

    // Read recieved data from SIO buffer
    for (int i = 0; i < responseSize; ++i) {
        responseBuffer[i] = pspUARTRead();
    }

    write(LOG_PATH, "Done\n");
    sceKernelUnlockMutex(command_mtx, 1);
    return status;
}

int write(const char *filename, const char *text) {
    SceUID fd = sceIoOpen(filename, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd < 0) {
        return fd; // error opening file
    }

    int result = sceIoWrite(fd, text, strlen(text));
    sceIoClose(fd);
    
    return result; // return number of bytes written or error code
}