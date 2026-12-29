CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic -pthread
LDFLAGS += -pthread

# `make SANITIZE=1` builds with AddressSanitizer and UndefinedBehaviorSanitizer.
ifeq ($(SANITIZE),1)
CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif

.PHONY: all test clean

all: server client

server: server.o chat.o
	$(CC) $(LDFLAGS) -o $@ $^

client: client.o chat.o
	$(CC) $(LDFLAGS) -o $@ $^

tests/test_chat: tests/test_chat.o chat.o
	$(CC) $(LDFLAGS) -o $@ $^

tests/test_chat.o: tests/test_chat.c chat.h
	$(CC) $(CFLAGS) -I. -c -o $@ $<

%.o: %.c chat.h
	$(CC) $(CFLAGS) -c -o $@ $<

test: all tests/test_chat
	./tests/test_chat
	python3 tests/test_integration.py

clean:
	rm -f server client *.o tests/*.o tests/test_chat
