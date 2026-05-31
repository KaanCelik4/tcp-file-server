#ifndef SERVER_H
#define SERVER_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <time.h>
#include <signal.h>
#include <stdarg.h>

#define DEFAULT_PORT   8080
#define BACKLOG        10
#define BUFFER_SIZE    4096
#define MAX_PATH_LEN   512
#define SERVER_ROOT    "./server_files"
#define LOG_FILE       "server.log"

#define CMD_LIST  "LIST"
#define CMD_GET   "GET"
#define CMD_PUT   "PUT"
#define CMD_QUIT  "QUIT"

#define RESP_OK       "200 OK"
#define RESP_ERROR    "400 ERROR"
#define RESP_NOTFOUND "404 NOT FOUND"
#define RESP_DENIED   "403 FORBIDDEN"
#define RESP_READY    "100 READY"

typedef struct {
    int  client_fd;
    char client_ip[INET_ADDRSTRLEN];
    int  client_port;
} client_ctx_t;

extern pthread_mutex_t log_mutex;

void  log_msg(const char *level, const char *fmt, ...);
int   is_path_safe(const char *filename);
void  send_line(int fd, const char *msg);
void  handle_list(int client_fd);
void  handle_get(int client_fd, const char *filename);
void  handle_put(int client_fd, const char *filename);
void *client_handler(void *arg);
void  run_server(int port);

#endif
