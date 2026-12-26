# *******************************************************************************************
#
#       The SGU-1 emulation, checked on the host. Needs gcc.
#
#       make        : runs the checks, printing each failure and a total.
#       make wav    : renders the example patches to build/*.wav, to listen to.
#       make bench  : times the render (the sgubench workloads).
#
# *******************************************************************************************

LIB = ../..
BUILD = build
SRC = $(LIB)/sgu1/src/sgu1.c
INC = $(LIB)/sgu1/include/sgu1_module.h
CFLAGS = -O2 -Wall -Werror -DRUNTIME -I$(LIB)/sgu1/include

all: $(BUILD)/harness
	$(BUILD)/harness

wav: $(BUILD)/render
	$(BUILD)/render $(BUILD)

bench: $(BUILD)/bench
	$(BUILD)/bench

$(BUILD)/%: %.c $(SRC) $(INC)
	mkdir -p $(BUILD)
	gcc $(CFLAGS) $< $(SRC) -lm -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all wav bench clean
