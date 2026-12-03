# Linux / macOS: make     Windows (cross, mingw-w64): make windows
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wpedantic
example: example.c zoyi.c zoyi.h
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -o $@ example.c zoyi.c -lm
windows: example.c zoyi.c zoyi.h
	x86_64-w64-mingw32-gcc $(CFLAGS) -o example.exe example.c zoyi.c -lsetupapi -static
clean:
	rm -f example example.exe screen.ppm
.PHONY: windows clean
