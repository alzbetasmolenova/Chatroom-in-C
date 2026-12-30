# Changelog

## Unreleased (fork)

### Fixed
- Stack buffer overflow when a message or name filled the receive buffer.
- One-second delay after every accepted connection.
- Client spinning at 100% CPU while waiting to exit.
- Client looping forever on EOF; client not exiting when the server stops.
- Race and off-by-one in the maximum-clients check.
- A failed send to one client aborting the broadcast to the remaining clients.
- Unchecked `accept`, `malloc`, `pthread_create`, `socket`; unvalidated port.
- Terminal escape sequences forwarded to other users (control characters are
  now replaced by the server and by the client).

### Added
- Line-based protocol, server-side name prefixes, duplicate-name rejection.
- Optional bind address (server) and host (client).
- Unit tests, end-to-end tests, sanitizer builds (ASan, UBSan, TSan) and
  GitHub Actions CI.

### Changed
- Build with `make`, which uses strict compiler warnings.

## Upstream

The history before the fork is in
[nikhilroxtomar/Chatroom-in-C](https://github.com/nikhilroxtomar/Chatroom-in-C).
