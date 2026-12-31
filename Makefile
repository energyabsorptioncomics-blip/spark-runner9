TARGET = spark
OBJS = main.o
CFLAGS = -O2 -G0 -Wall
ASFLAGS = $(CFLAGS)
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Spark Runner
LIBS = -lpspgum -lpspgu -lpspaudiolib -lpspaudio -lpsppower -lm

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
