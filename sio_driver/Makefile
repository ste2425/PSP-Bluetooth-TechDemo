TARGET = testg2d

OBJS = main.o exports.o glib2d.o 
#glib2d.o 
BUILD_PRX = 1
PRX_EXPORTS = exports.exp

# Use the kernel's small inbuilt libc
#USE_KERNEL_LIBC = 1
# Use only kernel libraries
#USE_KERNEL_LIBS = 1

CFLAGS = -Os -G0 -Wall -fno-builtin-printf
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBS = -lz -lpspgu -lm -lpspvram 

#LDFLAGS = -nostartfiles

PSPSDK=$(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

#all:
#	psp-build-exports -s $(PRX_EXPORTS)
#	mv sio_driver.S "../app/drivers/"
