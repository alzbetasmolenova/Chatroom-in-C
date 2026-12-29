# Chatroom in C

A small multi-user chatroom written in C, with a TCP server that handles every
client in its own POSIX thread and a terminal client.

> **Origin and authorship.** This is a fork of
> [nikhilroxtomar/Chatroom-in-C](https://github.com/nikhilroxtomar/Chatroom-in-C)
> by Nikhil Tomar, published under the Apache License 2.0, with a
> [video tutorial](https://youtu.be/fNerEo6Lstw). The design (a thread per
> client, a shared client table protected by a mutex, broadcast to everyone
> except the sender) comes from that project. The fork fixes memory-safety and
> concurrency bugs and adds tests and CI. Every modified file carries a notice,
> and the changes are listed [below](#changes-in-this-fork).

```text
$ ./client 8080
Please enter your name: alice
=== WELCOME TO THE CHATROOM ===
Type a message and press Enter. Type 'exit' or press Ctrl+D to leave.
bob has joined
bob: hi alice!
> hello bob
```

## Requirements

* Linux or macOS (POSIX sockets and threads)
* a C11 compiler (GCC or Clang) and `make`
* Python 3.8+ for the integration tests only

## Build and run

```bash
git clone https://github.com/alzbetasmolenova/Chatroom-in-C.git
cd Chatroom-in-C
make
```

Start the server, then open a terminal for each participant:

```bash
./server 8080
```

```bash
./client 8080
```

| Command | Description |
| --- | --- |
| `./server <port> [bind-address]` | Listen on `127.0.0.1` by default. Pass `0.0.0.0` to accept connections from other machines. |
| `./client <port> [host]` | Connect to `127.0.0.1` by default. `host` can be a hostname or an IP address. |

In the client, type a message and press Enter. Type `exit` or press Ctrl+D to
leave. Names must be 2–31 printable ASCII characters and unique in the room.

## Protocol

The protocol is plain text over TCP, one message per line (`\n` or `\r\n`):

1. The first line a client sends is its name.
2. Every following non-empty line is a chat message.
3. The server sends other clients `<name>: <message>`, `<name> has joined` and
   `<name> has left`. It prefixes names itself, so a client cannot speak under
   someone else's name.
4. On an invalid or duplicate name, or when the server is full (100 clients),
   the server replies with a line starting with `ERROR:` and closes the
   connection.

Lines longer than 2047 bytes are truncated. Because the protocol is plain
text, you can also connect with `nc 127.0.0.1 8080`.

## Tests

```bash
make test                 # unit tests (C) + end-to-end tests (Python)
make clean
make SANITIZE=1 test      # the same with AddressSanitizer + UBSan
```

`tests/test_chat.c` tests the line buffering, name and port validation.
`tests/test_integration.py` starts the real server and checks:

* broadcast, join and leave messages;
* name spoofing protection and rejection of invalid or duplicate names;
* messages split across packets;
* over-long messages, which crashed the original server;
* fast connections;
* the `client` binary itself, including a clean exit on `exit`, on EOF and
  when the server stops.

The GitHub Actions workflow runs these tests with GCC and Clang, with
sanitizers enabled.

## Security and deployment

This is a teaching project. Traffic is **unencrypted and unauthenticated**,
and messages are not stored. Run it on a trusted network (localhost or a LAN).
Do not expose it to the internet. For that, put it behind TLS (for example
`stunnel`) and add authentication first.

## Changes in this fork

Bugs fixed (all reproduced against the original code):

* **Stack buffer overflow in the server.** A message of 2048 bytes filled
  `buff_out` without a terminating NUL, and `strlen` read past the buffer.
  AddressSanitizer reports this as `stack-buffer-overflow`. A received name of
  32 bytes had the same problem.
* **Accept loop slept for 1 second after every connection**, so clients joined
  at one per second. A second client did not even receive its join notice
  within 3 seconds.
* **Client busy-waited at 100% CPU** in `while (1) { if (flag) ... }`.
* **Client looped forever on EOF** because the result of `fgets` was not
  checked. It also did not exit when the server went away.
* **Race and off-by-one in the client limit.** The limit was checked against a
  counter updated in other threads. Slots are now reserved under the mutex.
* **Failed delivery to one client stopped the broadcast** to everyone after it
  (`break` in the send loop). Partial writes were not handled either.
* Missing checks on `accept`, `malloc`, `pthread_create` and `socket`. The port
  was not validated (`atoi`), and the client address was printed with
  hand-written byte arithmetic and a port in network byte order.
* A client could send `alice: …` and appear as someone else. The server now
  adds name prefixes.

Other changes:

* Line-based protocol with a shared `chat.c`/`chat.h` module; duplicate names
  are rejected; configurable bind address and host.
* `Makefile` with `all`, `test`, `clean` and `SANITIZE=1` targets, and strict
  warnings. The README previously said `make Makefile compile`.
* Unit and integration tests, and CI on GitHub Actions.

## Licence

Apache License 2.0. See [LICENSE](LICENSE). Copyright of the original code
belongs to its author, Nikhil Tomar. The modifications in this fork are
released under the same licence.
