# make: EBOOT.PBP for a PSP that runs programs of your own, in PSP/GAME/PSPTEST of the memory stick
TARGET = psptest
OBJS = main.o
CXXFLAGS = -O2 -G0 -Wall -std=c++17 -fno-exceptions -fno-rtti
LIBS = -lpspgu -lpspsascore -lpsppower -lpspaudio -lstdc++ -lm
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = PSP test
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
