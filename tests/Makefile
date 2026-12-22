CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -Werror -I../components/bridge

all: test_bridge
	./test_bridge

test_bridge: test_bridge.c ../components/bridge/bridge.c ../components/bridge/bridge.h
	$(CC) $(CFLAGS) -o $@ test_bridge.c ../components/bridge/bridge.c

clean:
	rm -f test_bridge test_bridge.exe

.PHONY: all clean
