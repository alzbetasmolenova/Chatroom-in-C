/*
 * Chatroom client.
 *
 * Originally written by Nikhil Tomar (nikhilroxtomar/Chatroom-in-C),
 * licensed under the Apache License 2.0.
 * Modified in this fork: no busy-waiting, clean exit on EOF / server
 * disconnect, configurable host, input validation, fixed buffer handling.
 * See README.md, "Changes in this fork".
 */
#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "chat.h"

static int sockfd = -1;
static pthread_mutex_t out_mutex = PTHREAD_MUTEX_INITIALIZER;
static int interactive;

static void prompt(void)
{
	if (interactive) {
		printf("> ");
		fflush(stdout);
	}
}

static int print_line(const char *raw, void *ctx)
{
	(void)ctx;
	char line[LINE_MAX_LEN + 1];
	snprintf(line, sizeof(line), "%s", raw);
	sanitize_line(line); /* do not trust the server with our terminal either */
	pthread_mutex_lock(&out_mutex);
	if (interactive)
		printf("\r");
	printf("%s\n", line);
	prompt();
	fflush(stdout);
	pthread_mutex_unlock(&out_mutex);
	return 0;
}

/* Prints everything the server sends, line by line. When the server closes
 * the connection the whole program exits, because the main thread may be
 * blocked in fgets. */
static void *recv_thread(void *arg)
{
	(void)arg;
	char buf[1024];
	line_buffer_t lb;
	line_buffer_init(&lb);
	for (;;) {
		ssize_t n = recv(sockfd, buf, sizeof(buf), 0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		line_buffer_feed(&lb, buf, (size_t)n, print_line, NULL);
	}
	pthread_mutex_lock(&out_mutex);
	printf("\nDisconnected from server.\n");
	fflush(stdout);
	pthread_mutex_unlock(&out_mutex);
	exit(EXIT_SUCCESS);
}

static int connect_to(const char *host, const char *port)
{
	struct addrinfo hints, *res, *ai;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	int err = getaddrinfo(host, port, &hints, &res);
	if (err != 0) {
		fprintf(stderr, "ERROR: %s: %s\n", host, gai_strerror(err));
		return -1;
	}
	int fd = -1;
	for (ai = res; ai; ai = ai->ai_next) {
		fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0)
			continue;
		if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
			break;
		close(fd);
		fd = -1;
	}
	freeaddrinfo(res);
	if (fd < 0)
		fprintf(stderr, "ERROR: cannot connect to %s:%s: %s\n", host, port, strerror(errno));
	return fd;
}

int main(int argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "Usage: %s <port> [host]\n", argv[0]);
		return EXIT_FAILURE;
	}
	if (parse_port(argv[1]) < 0) {
		fprintf(stderr, "ERROR: invalid port '%s' (expected 1-65535)\n", argv[1]);
		return EXIT_FAILURE;
	}
	const char *host = argc == 3 ? argv[2] : "127.0.0.1";
	interactive = isatty(STDIN_FILENO);
	signal(SIGPIPE, SIG_IGN);

	char name[64];
	if (interactive)
		printf("Please enter your name: ");
	fflush(stdout);
	if (!fgets(name, sizeof(name), stdin)) {
		fprintf(stderr, "ERROR: no name entered\n");
		return EXIT_FAILURE;
	}
	trim_newline(name);
	if (!valid_name(name)) {
		fprintf(stderr, "Name must be %d-%d printable characters.\n", NAME_MIN, NAME_MAX_LEN);
		return EXIT_FAILURE;
	}

	sockfd = connect_to(host, argv[1]);
	if (sockfd < 0)
		return EXIT_FAILURE;

	char line[LINE_MAX_LEN + 2];
	snprintf(line, sizeof(line), "%s\n", name);
	if (send_all(sockfd, line, strlen(line)) < 0) {
		perror("ERROR: send");
		return EXIT_FAILURE;
	}

	printf("=== WELCOME TO THE CHATROOM ===\n");
	printf("Type a message and press Enter. Type 'exit' or press Ctrl+D to leave.\n");
	fflush(stdout);

	pthread_t tid;
	int err = pthread_create(&tid, NULL, recv_thread, NULL);
	if (err != 0) {
		fprintf(stderr, "ERROR: pthread_create: %s\n", strerror(err));
		return EXIT_FAILURE;
	}

	pthread_mutex_lock(&out_mutex);
	prompt();
	pthread_mutex_unlock(&out_mutex);

	while (fgets(line, sizeof(line), stdin)) {
		size_t len = strlen(line);
		if (len > 0 && line[len - 1] != '\n' && !feof(stdin)) {
			/* Line longer than the buffer: send what we have, skip the rest. */
			int c;
			while ((c = getchar()) != '\n' && c != EOF)
				;
		}
		trim_newline(line);
		if (strcmp(line, "exit") == 0)
			break;
		if (line[0] != '\0') {
			len = strlen(line);
			line[len] = '\n';
			if (send_all(sockfd, line, len + 1) < 0)
				break;
		}
		pthread_mutex_lock(&out_mutex);
		prompt();
		pthread_mutex_unlock(&out_mutex);
	}

	/* Let the server see a clean disconnect; the receive thread then sees EOF
	 * and exits the process after printing anything still in flight. */
	shutdown(sockfd, SHUT_WR);
	pthread_join(tid, NULL);
	return EXIT_SUCCESS;
}
