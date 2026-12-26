#
#		The 65C816 core's tests : Tom Harte's single step tests (the first ~350 of each of
#		the 512 files, at a fixed version), run on the PC. "make" fetches them the first time.
#
HARTE_VERSION = 307c63f5673c8c6b861c52f71ddb89212a227480
CFLAGS = -O2 -Wall -Werror -I../include

all: build/harness build/harte/ff.n.txt
	build/harness build/harte

build/harness: harness.c ../include/c816_execute.h ../include/cpu65816.h ../src/c816_state.c
	mkdir -p build
	$(CC) $(CFLAGS) harness.c ../src/c816_state.c -o build/harness

build/harte/ff.n.txt:
	mkdir -p build/harte ; echo $(HARTE_VERSION) >build/harte/VERSION
	python3 fetch.py build/harte $(HARTE_VERSION)

verbose: build/harness
	build/harness build/harte -v

.PHONY: all verbose
