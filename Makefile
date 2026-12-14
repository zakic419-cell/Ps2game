EE_BIN = past_self.elf
EE_OBJS = main.o

GSKIT ?= /usr/local/ps2dev/gsKit
PS2SDK ?= /usr/local/ps2dev/ps2sdk

EE_INCS += -I$(GSKIT)/include -I$(GSKIT)/ee/dma/include -I$(GSKIT)/ee/gs/include
EE_LDFLAGS += -L$(GSKIT)/lib -L$(GSKIT)/ee/dma/lib -L$(GSKIT)/ee/gs/lib
EE_LIBS = -lgskit -ldmakit -lpad -lkernel

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
