/*
 * Shared helpers for the chatroom server and client.
 *
 * Part of a fork of nikhilroxtomar/Chatroom-in-C (Apache License 2.0).
 * This file was added in the fork; see README.md, "Changes in this fork".
 */
#include "chat.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

void line_buffer_init(line_buffer_t *lb)
{
	lb->len = 0;
	lb->overflow = 0;
	lb->data[0] = '\0';
}

int line_buffer_feed(line_buffer_t *lb, const char *bytes, size_t n,
		int (*on_line)(const char *line, void *ctx), void *ctx)
{
	for (size_t i = 0; i < n; i++) {
		char c = bytes[i];
		if (c == '\n') {
			if (lb->len > 0 && lb->data[lb->len - 1] == '\r')
				lb->len--;
			lb->data[lb->len] = '\0';
			lb->len = 0;
			lb->overflow = 0;
			int rc = on_line(lb->data, ctx);
			if (rc != 0)
				return rc;
		} else if (lb->len < LINE_MAX_LEN) {
			lb->data[lb->len++] = c;
		} else {
			lb->overflow = 1; /* drop the rest of an over-long line */
		}
	}
	return 0;
}

int valid_name(const char *name)
{
	size_t len = strlen(name);
	if (len < NAME_MIN || len > NAME_MAX_LEN)
		return 0;
	if (name[0] == ' ' || name[len - 1] == ' ')
		return 0;
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)name[i];
		if (c < 0x20 || c > 0x7e)
			return 0;
	}
	return 1;
}

int parse_port(const char *s)
{
	char *end;
	errno = 0;
	long v = strtol(s, &end, 10);
	if (errno != 0 || end == s || *end != '\0' || v < 1 || v > 65535)
		return -1;
	return (int)v;
}

int send_all(int fd, const char *buf, size_t len)
{
	while (len > 0) {
		ssize_t n = send(fd, buf, len, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		buf += n;
		len -= (size_t)n;
	}
	return 0;
}

void trim_newline(char *s)
{
	size_t len = strlen(s);
	if (len > 0 && s[len - 1] == '\n')
		s[--len] = '\0';
	if (len > 0 && s[len - 1] == '\r')
		s[--len] = '\0';
}
