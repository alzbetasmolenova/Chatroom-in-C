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

/* Length of the valid UTF-8 sequence starting at s (1-4), or 0 if invalid. */
static size_t utf8_sequence(const unsigned char *s, unsigned *codepoint)
{
	unsigned c = s[0];
	size_t len;
	unsigned cp, min;
	if (c < 0x80) {
		*codepoint = c;
		return 1;
	} else if ((c & 0xE0) == 0xC0) {
		len = 2, cp = c & 0x1F, min = 0x80;
	} else if ((c & 0xF0) == 0xE0) {
		len = 3, cp = c & 0x0F, min = 0x800;
	} else if ((c & 0xF8) == 0xF0) {
		len = 4, cp = c & 0x07, min = 0x10000;
	} else {
		return 0;
	}
	for (size_t i = 1; i < len; i++) {
		if ((s[i] & 0xC0) != 0x80)
			return 0; /* also stops at the terminating NUL */
		cp = (cp << 6) | (s[i] & 0x3F);
	}
	if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
		return 0; /* overlong encoding, out of range or surrogate */
	*codepoint = cp;
	return len;
}

void sanitize_line(char *s)
{
	unsigned char *in = (unsigned char *)s;
	unsigned char *out = in;
	while (*in) {
		unsigned cp;
		size_t len = utf8_sequence(in, &cp);
		if (len == 0) {
			*out++ = '?';
			in++;
		} else if (cp == '\t') {
			*out++ = ' ';
			in++;
		} else if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) {
			*out++ = '?';
			in += len;
		} else {
			while (len--)
				*out++ = *in++;
		}
	}
	*out = '\0';
}

void trim_newline(char *s)
{
	size_t len = strlen(s);
	if (len > 0 && s[len - 1] == '\n')
		s[--len] = '\0';
	if (len > 0 && s[len - 1] == '\r')
		s[--len] = '\0';
}
