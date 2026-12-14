EE_BIN = pastself.elf
EE_OBJS = main.o
EE_INCS += -I/usr/local/ps2dev/gsKit/include -I/usr/local/ps2dev/gsKit/ee/dma/include -I/usr/local/ps2dev/gsKit/ee/gs/include
EE_LIBS += -L/usr/local/ps2dev/gsKit/lib -L/usr/local/ps2dev/gsKit/ee/gs/lib -lgskit -ldmakit -lpad -lmc -lkernel

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
