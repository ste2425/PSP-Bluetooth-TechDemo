TARGET = sio_driver
#OBJS = sio_driver.o exports.o imports.o
OBJS = main.o exports.o imports.o sio_driver.o btCtr.o

BUILD_PRX = 1
PRX_EXPORTS = exports.exp

# Use the kernel's small inbuilt libc
USE_KERNEL_LIBC = 1
# Use only kernel libraries
USE_KERNEL_LIBS = 1

INCDIR = ../libs/include 
CFLAGS = -Os -G0 -Wall -fno-builtin-printf
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

ifdef DEBUG
CFLAGS += -DDEBUG
CXXFLAGS += -DDEBUG
ASFLAGS += -DDEBUG
endif


LIBS = -lpsphprm_driver -lpspdebug -lpspdisplay

LDFLAGS = -nostartfiles

PSPSDK=$(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak

#all:
#	psp-build-exports -s $(PRX_EXPORTS)
#	mv sio_driver.S "../app/drivers/"
