# OpenHV Classic — host tests and Retro68 68k / PowerPC builds.

RETRO68 ?= /Users/tycho/opt/Retro68-build/toolchain
HOST_CC ?= cc
HOST_CFLAGS ?= -std=c99 -Wall -Wextra -O2 -Isrc

.PHONY: all assets test 68k ppc clean

all: assets test 68k ppc

assets:
	python3 tools/convert_assets.py

test: assets tests/test_core
	./tests/test_core

tests/test_core: tests/test_core.c src/hv_map.c src/hv_path.c src/hv_world.c src/hv_render.c \
		src/hv_types.h src/hv_map.h src/hv_path.h src/hv_world.h src/hv_render.h \
		src/generated_assets.h
	$(HOST_CC) $(HOST_CFLAGS) -o $@ tests/test_core.c src/hv_map.c src/hv_path.c src/hv_world.c src/hv_render.c

68k: assets
	cmake -S . -B build-68k -DCMAKE_TOOLCHAIN_FILE=$(RETRO68)/m68k-apple-macos/cmake/retro68.toolchain.cmake
	cmake --build build-68k
	mkdir -p dist
	cp build-68k/OpenHV.bin dist/OpenHV-68k.bin
	cp build-68k/OpenHV.dsk dist/OpenHV-68k.dsk

ppc: assets
	cmake -S . -B build-ppc -DCMAKE_TOOLCHAIN_FILE=$(RETRO68)/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
	cmake --build build-ppc
	mkdir -p dist
	cp build-ppc/OpenHV.bin dist/OpenHV-PPC.bin
	cp build-ppc/OpenHV.dsk dist/OpenHV-PPC.dsk

clean:
	rm -rf build-68k build-ppc dist tests/test_core
