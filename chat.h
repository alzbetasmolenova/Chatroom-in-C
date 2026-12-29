/*
 * Shared helpers for the chatroom server and client.
 *
 * Part of a fork of nikhilroxtomar/Chatroom-in-C (Apache License 2.0).
 * This file was added in the fork; see README.md, "Changes in this fork".
 */
#ifndef CHAT_H
#define CHAT_H

#include <stddef.h>
#include <sys/types.h>

#define NAME_MIN 2
#define NAME_MAX_LEN 31 /* excluding the terminating NUL */
#define LINE_MAX_LEN 2047 /* longest accepted line, excluding '\n' and NUL */

/* Accumulates bytes received from a stream socket and splits them into lines. */
typedef struct {
	char data[LINE_MAX_LEN + 1];
	size_t len;
	int overflow; /* the current line exceeded LINE_MAX_LEN and is being skipped */
} line_buffer_t;

void line_buffer_init(line_buffer_t *lb);

/*
 * Feed `n` bytes into the buffer. For every complete line, `on_line(line, ctx)`
 * is called with a NUL-terminated string without the trailing "\n" or "\r\n".
 * Lines longer than LINE_MAX_LEN are truncated to LINE_MAX_LEN bytes.
 * Stops early and returns the callback's value if it returns non-zero.
 */
int line_buffer_feed(line_buffer_t *lb, const char *bytes, size_t n,
		int (*on_line)(const char *line, void *ctx), void *ctx);

/* Returns 1 if `name` is 2..31 printable ASCII characters with no leading or
 * trailing space, otherwise 0. */
int valid_name(const char *name);

/* Parses a TCP port (1..65535). Returns the port or -1 on error. */
int parse_port(const char *s);

/* Writes the whole buffer, retrying on partial writes and EINTR. Never raises
 * SIGPIPE. Returns 0 on success, -1 on error. */
int send_all(int fd, const char *buf, size_t len);

/*
 * Makes a received line safe to print on a terminal, in place: control
 * characters (C0, DEL and the C1 range U+0080..U+009F) and bytes that are not
 * valid UTF-8 are replaced with '?', tabs with a space. Valid UTF-8 text, such
 * as accented letters, is kept. This prevents one user from sending terminal
 * escape sequences (clearing screens, faking messages) to everyone else.
 */
void sanitize_line(char *s);

/* Removes a trailing "\n" or "\r\n" in place. */
void trim_newline(char *s);

#endif
