/*
 * Multi-threaded chatroom server.
 *
 * Originally written by Nikhil Tomar (nikhilroxtomar/Chatroom-in-C),
 * licensed under the Apache License 2.0.
 * Modified in this fork: line-based protocol, server-side name prefixes,
 * input validation, fixed buffer overflows and client-limit race, error
 * handling. See README.md, "Changes in this fork".
 */
#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "chat.h"

#define MAX_CLIENTS 100
#define SEND_TIMEOUT_SEC 5

typedef struct {
	struct sockaddr_in address;
	int sockfd;
	int uid;
	char name[NAME_MAX_LEN + 1];
	int joined; /* name accepted, receives broadcasts */
} client_t;

static client_t *clients[MAX_CLIENTS];
static pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;
static int next_uid = 1;

static void format_addr(const struct sockaddr_in *addr, char *out, size_t outlen)
{
	char ip[INET_ADDRSTRLEN] = "?";
	inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));
	snprintf(out, outlen, "%s:%u", ip, (unsigned)ntohs(addr->sin_port));
}

/* Reserves a slot for the client. Returns 0, or -1 if the server is full. */
static int clients_add(client_t *cl)
{
	int rc = -1;
	pthread_mutex_lock(&clients_mutex);
	for (int i = 0; i < MAX_CLIENTS; ++i) {
		if (!clients[i]) {
			clients[i] = cl;
			rc = 0;
			break;
		}
	}
	pthread_mutex_unlock(&clients_mutex);
	return rc;
}

static void clients_remove(int uid)
{
	pthread_mutex_lock(&clients_mutex);
	for (int i = 0; i < MAX_CLIENTS; ++i) {
		if (clients[i] && clients[i]->uid == uid) {
			clients[i] = NULL;
			break;
		}
	}
	pthread_mutex_unlock(&clients_mutex);
}

/* Marks the client as joined unless another joined client uses the same name. */
static int clients_join(client_t *cl, const char *name)
{
	int rc = 0;
	pthread_mutex_lock(&clients_mutex);
	for (int i = 0; i < MAX_CLIENTS; ++i) {
		if (clients[i] && clients[i]->joined && strcmp(clients[i]->name, name) == 0) {
			rc = -1;
			break;
		}
	}
	if (rc == 0) {
		size_t n = strlen(name); /* valid_name() guarantees n <= NAME_MAX_LEN */
		if (n >= sizeof(cl->name))
			n = sizeof(cl->name) - 1;
		memcpy(cl->name, name, n);
		cl->name[n] = '\0';
		cl->joined = 1;
	}
	pthread_mutex_unlock(&clients_mutex);
	return rc;
}

/* Sends a message to every joined client except the sender. A failure to
 * deliver to one client does not affect the others. */
static void broadcast(const char *msg, int sender_uid)
{
	size_t len = strlen(msg);
	pthread_mutex_lock(&clients_mutex);
	for (int i = 0; i < MAX_CLIENTS; ++i) {
		client_t *c = clients[i];
		if (c && c->joined && c->uid != sender_uid) {
			if (send_all(c->sockfd, msg, len) < 0) {
				/* Unblock the client's reader; its thread cleans up. */
				shutdown(c->sockfd, SHUT_RDWR);
			}
		}
	}
	pthread_mutex_unlock(&clients_mutex);
}

static int on_client_line(const char *raw, void *ctx)
{
	client_t *cli = ctx;
	char out[NAME_MAX_LEN + LINE_MAX_LEN + 4];
	char line[LINE_MAX_LEN + 1];

	snprintf(line, sizeof(line), "%s", raw);
	sanitize_line(line);

	if (!cli->joined) {
		if (!valid_name(line)) {
			const char *msg = "ERROR: invalid name (2-31 printable characters)\n";
			send_all(cli->sockfd, msg, strlen(msg));
			return -1;
		}
		if (clients_join(cli, line) < 0) {
			const char *msg = "ERROR: name already in use\n";
			send_all(cli->sockfd, msg, strlen(msg));
			return -1;
		}
		snprintf(out, sizeof(out), "%s has joined\n", cli->name);
		printf("%s", out);
		fflush(stdout);
		broadcast(out, cli->uid);
		return 0;
	}

	if (line[0] == '\0')
		return 0; /* ignore empty messages */

	snprintf(out, sizeof(out), "%s: %s\n", cli->name, line);
	printf("%s", out);
	fflush(stdout);
	broadcast(out, cli->uid);
	return 0;
}

static void *handle_client(void *arg)
{
	client_t *cli = arg;
	line_buffer_t lb;
	char buf[1024];

	line_buffer_init(&lb);
	for (;;) {
		ssize_t n = recv(cli->sockfd, buf, sizeof(buf), 0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		if (line_buffer_feed(&lb, buf, (size_t)n, on_client_line, cli) != 0)
			break;
	}

	int was_joined = cli->joined;
	clients_remove(cli->uid);
	if (was_joined) {
		char out[NAME_MAX_LEN + 16];
		snprintf(out, sizeof(out), "%s has left\n", cli->name);
		printf("%s", out);
		fflush(stdout);
		broadcast(out, cli->uid);
	}
	close(cli->sockfd);
	free(cli);
	return NULL;
}

int main(int argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "Usage: %s <port> [bind-address]\n", argv[0]);
		fprintf(stderr, "Default bind address is 127.0.0.1; use 0.0.0.0 for all interfaces.\n");
		return EXIT_FAILURE;
	}
	int port = parse_port(argv[1]);
	if (port < 0) {
		fprintf(stderr, "ERROR: invalid port '%s' (expected 1-65535)\n", argv[1]);
		return EXIT_FAILURE;
	}
	const char *ip = argc == 3 ? argv[2] : "127.0.0.1";

	struct sockaddr_in serv_addr;
	memset(&serv_addr, 0, sizeof(serv_addr));
	serv_addr.sin_family = AF_INET;
	serv_addr.sin_port = htons((uint16_t)port);
	if (inet_pton(AF_INET, ip, &serv_addr.sin_addr) != 1) {
		fprintf(stderr, "ERROR: invalid IPv4 address '%s'\n", ip);
		return EXIT_FAILURE;
	}

	/* Writes to a disconnected client must not kill the server. */
	signal(SIGPIPE, SIG_IGN);

	int listenfd = socket(AF_INET, SOCK_STREAM, 0);
	if (listenfd < 0) {
		perror("ERROR: socket");
		return EXIT_FAILURE;
	}
	int option = 1;
	if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &option, sizeof(option)) < 0) {
		perror("ERROR: setsockopt failed");
		return EXIT_FAILURE;
	}
	if (bind(listenfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
		perror("ERROR: Socket binding failed");
		return EXIT_FAILURE;
	}
	if (listen(listenfd, 16) < 0) {
		perror("ERROR: Socket listening failed");
		return EXIT_FAILURE;
	}

	printf("=== WELCOME TO THE CHATROOM ===\n");
	printf("Listening on %s:%d\n", ip, port);
	fflush(stdout);

	for (;;) {
		struct sockaddr_in cli_addr;
		socklen_t clilen = sizeof(cli_addr);
		int connfd = accept(listenfd, (struct sockaddr *)&cli_addr, &clilen);
		if (connfd < 0) {
			if (errno != EINTR)
				perror("ERROR: accept");
			continue;
		}

		/* A client that stops reading must not block broadcasts forever. */
		struct timeval tv = { .tv_sec = SEND_TIMEOUT_SEC, .tv_usec = 0 };
		setsockopt(connfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

		client_t *cli = calloc(1, sizeof(*cli));
		if (!cli) {
			perror("ERROR: calloc");
			close(connfd);
			continue;
		}
		cli->address = cli_addr;
		cli->sockfd = connfd;
		cli->uid = next_uid++;

		if (clients_add(cli) < 0) {
			char addr[64];
			format_addr(&cli_addr, addr, sizeof(addr));
			printf("Max clients reached. Rejected: %s\n", addr);
			fflush(stdout);
			const char *msg = "ERROR: server full\n";
			send_all(connfd, msg, strlen(msg));
			close(connfd);
			free(cli);
			continue;
		}

		pthread_t tid;
		int err = pthread_create(&tid, NULL, handle_client, cli);
		if (err != 0) {
			fprintf(stderr, "ERROR: pthread_create: %s\n", strerror(err));
			clients_remove(cli->uid);
			close(connfd);
			free(cli);
			continue;
		}
		pthread_detach(tid);
	}
}
