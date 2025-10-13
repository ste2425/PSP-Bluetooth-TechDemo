TARGET = sio_driver
OBJS = sio_driver.o exports.o imports.o

PRX_EXPORTS = exports.exp

# Use the kernel's small inbuilt libc
USE_KERNEL_LIBC = 1
# Use only kernel libraries
USE_KERNEL_LIBS = 1

INCDIR = ../libs/include 
CFLAGS = -Os -G0 -Wall -fno-builtin-printf
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR  = ../libs/lib

LDFLAGS = -nostartfiles
LIBS = -lpspsdk -lpsphprm_driver libs/libpspsystemctrl_user.a libs/libpspsystemctrl_kernel.a libs/libpspkubridge.a

PSPSDK=$(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak

all:
	psp-build-exports -s $(PRX_EXPORTS)
	mv sio_driver.S "../app/drivers/"
