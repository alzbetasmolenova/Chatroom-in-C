/* Unit tests for chat.c. Added in the fork; Apache License 2.0. */
#include <stdio.h>
#include <string.h>

#include "chat.h"

static int failures;

#define CHECK(cond)                                                         \
	do {                                                                \
		if (!(cond)) {                                              \
			fprintf(stderr, "%s:%d: FAILED: %s\n", __FILE__,    \
				__LINE__, #cond);                           \
			failures++;                                         \
		}                                                           \
	} while (0)

#define MAX_LINES 8
typedef struct {
	char lines[MAX_LINES][LINE_MAX_LEN + 1];
	int count;
	int stop_after;
} collector_t;

static int collect(const char *line, void *ctx)
{
	collector_t *c = ctx;
	if (c->count < MAX_LINES)
		snprintf(c->lines[c->count], sizeof(c->lines[0]), "%s", line);
	c->count++;
	return c->stop_after && c->count >= c->stop_after ? 7 : 0;
}

static void test_lines_split_across_reads(void)
{
	line_buffer_t lb;
	collector_t c = { 0 };
	line_buffer_init(&lb);
	CHECK(line_buffer_feed(&lb, "hel", 3, collect, &c) == 0);
	CHECK(c.count == 0);
	CHECK(line_buffer_feed(&lb, "lo\nwor", 6, collect, &c) == 0);
	CHECK(c.count == 1 && strcmp(c.lines[0], "hello") == 0);
	CHECK(line_buffer_feed(&lb, "ld\r\n\n", 5, collect, &c) == 0);
	CHECK(c.count == 3);
	CHECK(strcmp(c.lines[1], "world") == 0);
	CHECK(strcmp(c.lines[2], "") == 0);
}

static void test_long_line_is_truncated(void)
{
	static char input[LINE_MAX_LEN + 100];
	line_buffer_t lb;
	collector_t c = { 0 };
	memset(input, 'x', sizeof(input));
	input[sizeof(input) - 1] = '\n';
	line_buffer_init(&lb);
	CHECK(line_buffer_feed(&lb, input, sizeof(input), collect, &c) == 0);
	CHECK(c.count == 1);
	CHECK(strlen(c.lines[0]) == LINE_MAX_LEN);
	/* The buffer is usable again afterwards. */
	CHECK(line_buffer_feed(&lb, "ok\n", 3, collect, &c) == 0);
	CHECK(c.count == 2 && strcmp(c.lines[1], "ok") == 0);
}

static void test_callback_can_stop_processing(void)
{
	line_buffer_t lb;
	collector_t c = { .stop_after = 1 };
	line_buffer_init(&lb);
	CHECK(line_buffer_feed(&lb, "a\nb\n", 4, collect, &c) == 7);
	CHECK(c.count == 1);
}

static void test_valid_name(void)
{
	CHECK(valid_name("al"));
	CHECK(valid_name("Alice Smith"));
	CHECK(valid_name("abcdefghijklmnopqrstuvwxyz01234")); /* 31 chars */
	CHECK(!valid_name("abcdefghijklmnopqrstuvwxyz012345")); /* 32 chars */
	CHECK(!valid_name(""));
	CHECK(!valid_name("a"));
	CHECK(!valid_name(" bob"));
	CHECK(!valid_name("bob "));
	CHECK(!valid_name("bo\tb"));
	CHECK(!valid_name("bo\x1b[31mb"));
}

static void test_parse_port(void)
{
	CHECK(parse_port("1") == 1);
	CHECK(parse_port("8080") == 8080);
	CHECK(parse_port("65535") == 65535);
	CHECK(parse_port("0") == -1);
	CHECK(parse_port("65536") == -1);
	CHECK(parse_port("-1") == -1);
	CHECK(parse_port("80x") == -1);
	CHECK(parse_port("") == -1);
	CHECK(parse_port("99999999999999999999") == -1);
}

static void test_trim_newline(void)
{
	char a[] = "hi\r\n", b[] = "hi\n", c[] = "hi", d[] = "";
	trim_newline(a);
	trim_newline(b);
	trim_newline(c);
	trim_newline(d);
	CHECK(strcmp(a, "hi") == 0);
	CHECK(strcmp(b, "hi") == 0);
	CHECK(strcmp(c, "hi") == 0);
	CHECK(strcmp(d, "") == 0);
}

static void test_sanitize_line(void)
{
	char a[] = "hi \x1b[2J\x1b[31mred\x07 end";
	char b[] = "tab\there \xc5\xbe\xc4\x8d \xe2\x82\xac \xf0\x9f\x98\x80";
	char c[] = "c1:\xc2\x9b" "31m raw:\x9b bad:\xc3 trunc:\xe2\x82";
	char d[] = "overlong:\xc0\xaf surrogate:\xed\xa0\x80 del:\x7f";
	sanitize_line(a);
	sanitize_line(b);
	sanitize_line(c);
	sanitize_line(d);
	CHECK(strcmp(a, "hi ?[2J?[31mred? end") == 0);
	CHECK(strcmp(b, "tab here \xc5\xbe\xc4\x8d \xe2\x82\xac \xf0\x9f\x98\x80") == 0);
	CHECK(strcmp(c, "c1:?31m raw:? bad:? trunc:??") == 0);
	CHECK(strcmp(d, "overlong:?? surrogate:??? del:?") == 0);
}

int main(void)
{
	test_lines_split_across_reads();
	test_long_line_is_truncated();
	test_callback_can_stop_processing();
	test_valid_name();
	test_parse_port();
	test_trim_newline();
	test_sanitize_line();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	printf("unit tests: all checks passed\n");
	return 0;
}
