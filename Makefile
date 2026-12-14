EE_BIN = past_self.elf
EE_OBJS = main.o
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lkernel

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
