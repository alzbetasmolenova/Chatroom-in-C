CC      ?= cc
# CFLAGS and LDFLAGS are for the user (e.g. `make CFLAGS="-O0 -g"`); the flags
# the project needs are kept separately so that overriding them is safe.
CFLAGS  ?= -O2 -g
WARN     = -Wall -Wextra -Wpedantic
ALL_CFLAGS  = -std=c11 $(WARN) -pthread $(CFLAGS)
ALL_LDFLAGS = -pthread $(LDFLAGS)

# `make SANITIZE=1` builds with AddressSanitizer and UndefinedBehaviorSanitizer,
# `make SANITIZE=thread` with ThreadSanitizer. `make WERROR=1` turns warnings
# into errors (used in CI).
ifeq ($(SANITIZE),1)
ALL_CFLAGS  += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
ALL_LDFLAGS += -fsanitize=address,undefined
endif
ifeq ($(SANITIZE),thread)
ALL_CFLAGS  += -fsanitize=thread
ALL_LDFLAGS += -fsanitize=thread
endif
ifeq ($(WERROR),1)
ALL_CFLAGS  += -Werror
endif

.PHONY: all test clean

all: server client

server: server.o chat.o
	$(CC) $(ALL_LDFLAGS) -o $@ $^

client: client.o chat.o
	$(CC) $(ALL_LDFLAGS) -o $@ $^

tests/test_chat: tests/test_chat.o chat.o
	$(CC) $(ALL_LDFLAGS) -o $@ $^

tests/test_chat.o: tests/test_chat.c chat.h
	$(CC) $(ALL_CFLAGS) -I. -c -o $@ $<

%.o: %.c chat.h
	$(CC) $(ALL_CFLAGS) -c -o $@ $<

test: all tests/test_chat
	./tests/test_chat
	python3 tests/test_integration.py

clean:
	rm -f server client *.o tests/*.o tests/test_chat
