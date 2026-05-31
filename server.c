#include "server.h"

pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE    *log_fp    = NULL;

void log_msg(const char *level, const char *fmt, ...)
{
    time_t now = time(NULL);
    char   tbuf[32];
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", &tm_info);

    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);

    pthread_mutex_lock(&log_mutex);
    printf("[%s] [%s] ", tbuf, level);
    vprintf(fmt, ap);
    printf("\n");
    if (log_fp) {
        fprintf(log_fp, "[%s] [%s] ", tbuf, level);
        vfprintf(log_fp, fmt, ap2);
        fprintf(log_fp, "\n");
        fflush(log_fp);
    }
    pthread_mutex_unlock(&log_mutex);
    va_end(ap2);
    va_end(ap);
}

int is_path_safe(const char *filename)
{
    if (!filename || filename[0] == '\0') return 0;
    if (strstr(filename, ".."))           return 0;
    if (strchr(filename, '/'))            return 0;
    if (strchr(filename, '\\'))           return 0;
    return 1;
}

void send_line(int fd, const char *msg)
{
    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s\n", msg);
    send(fd, buf, strlen(buf), 0);
}

void handle_list(int client_fd)
{
    DIR           *dir;
    struct dirent *entry;
    struct stat    st;
    char           filepath[MAX_PATH_LEN];

    dir = opendir(SERVER_ROOT);
    if (!dir) {
        send_line(client_fd, RESP_ERROR);
        log_msg("ERROR", "LIST: opendir basarisiz: %s", strerror(errno));
        return;
    }
    send_line(client_fd, RESP_OK);
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        snprintf(filepath, sizeof(filepath), "%s/%s", SERVER_ROOT, entry->d_name);
        if (stat(filepath, &st) == 0 && S_ISREG(st.st_mode)) {
            char line[MAX_PATH_LEN + 32];
            snprintf(line, sizeof(line), "%s (%ld bytes)", entry->d_name, (long)st.st_size);
            send_line(client_fd, line);
        }
    }
    closedir(dir);
    send_line(client_fd, "END");
    log_msg("INFO", "LIST tamamlandi (fd=%d)", client_fd);
}

void handle_get(int client_fd, const char *filename)
{
    if (!is_path_safe(filename)) {
        send_line(client_fd, RESP_DENIED);
        log_msg("WARN", "GET: guvensiz yol engellendi: %s", filename);
        return;
    }
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", SERVER_ROOT, filename);

    struct stat st;
    if (stat(filepath, &st) != 0 || !S_ISREG(st.st_mode)) {
        send_line(client_fd, RESP_NOTFOUND);
        log_msg("WARN", "GET: dosya bulunamadi: %s", filename);
        return;
    }
    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        send_line(client_fd, RESP_ERROR);
        return;
    }
    char header[64];
    snprintf(header, sizeof(header), "%s %ld", RESP_OK, (long)st.st_size);
    send_line(client_fd, header);

    char    buf[BUFFER_SIZE];
    ssize_t n;
    long    total = 0;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        ssize_t sent = 0;
        while (sent < n) {
            ssize_t w = send(client_fd, buf + sent, n - sent, 0);
            if (w <= 0) goto done;
            sent  += w;
            total += w;
        }
    }
done:
    close(fd);
    log_msg("INFO", "GET: '%s' gonderildi (%ld bytes)", filename, total);
}

void handle_put(int client_fd, const char *filename)
{
    if (!is_path_safe(filename)) {
        send_line(client_fd, RESP_DENIED);
        log_msg("WARN", "PUT: guvensiz yol engellendi: %s", filename);
        return;
    }
    send_line(client_fd, RESP_READY);

    char sizebuf[64];
    memset(sizebuf, 0, sizeof(sizebuf));
    ssize_t r = recv(client_fd, sizebuf, sizeof(sizebuf) - 1, 0);
    if (r <= 0) { log_msg("ERROR", "PUT: boyut alinamadi"); return; }
    sizebuf[strcspn(sizebuf, "\r\n")] = '\0';
    long filesize = atol(sizebuf);
    if (filesize < 0) { send_line(client_fd, RESP_ERROR); return; }

    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", SERVER_ROOT, filename);
    int fd = open(filepath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        send_line(client_fd, RESP_ERROR);
        return;
    }
    send_line(client_fd, RESP_OK);

    char  buf[BUFFER_SIZE];
    long  remaining = filesize;
    long  total     = 0;
    while (remaining > 0) {
        ssize_t to_read = (remaining < (long)sizeof(buf)) ? remaining : (long)sizeof(buf);
        ssize_t n = recv(client_fd, buf, to_read, 0);
        if (n <= 0) break;
        write(fd, buf, n);
        total     += n;
        remaining -= n;
    }
    close(fd);
    send_line(client_fd, RESP_OK);
    log_msg("INFO", "PUT: '%s' alindi (%ld bytes)", filename, total);
}

void *client_handler(void *arg)
{
    client_ctx_t *ctx = (client_ctx_t *)arg;
    int  cfd  = ctx->client_fd;
    char ip[INET_ADDRSTRLEN];
    strncpy(ip, ctx->client_ip, INET_ADDRSTRLEN);
    int  port = ctx->client_port;
    free(ctx);

    log_msg("INFO", "Yeni baglanti: %s:%d (fd=%d)", ip, port, cfd);

    char buf[BUFFER_SIZE];
    while (1) {
        memset(buf, 0, sizeof(buf));
        ssize_t n = recv(cfd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        buf[strcspn(buf, "\r\n")] = '\0';
        if (strlen(buf) == 0) continue;

        log_msg("INFO", "Komut [%s:%d]: '%s'", ip, port, buf);

        char cmd[64]             = {0};
        char arg1[MAX_PATH_LEN]  = {0};
        sscanf(buf, "%63s %511s", cmd, arg1);

        if      (strcmp(cmd, CMD_LIST) == 0) { handle_list(cfd); }
        else if (strcmp(cmd, CMD_GET)  == 0) {
            if (arg1[0] == '\0') send_line(cfd, RESP_ERROR);
            else handle_get(cfd, arg1);
        }
        else if (strcmp(cmd, CMD_PUT)  == 0) {
            if (arg1[0] == '\0') send_line(cfd, RESP_ERROR);
            else handle_put(cfd, arg1);
        }
        else if (strcmp(cmd, CMD_QUIT) == 0) {
            send_line(cfd, "200 BYE");
            break;
        }
        else { send_line(cfd, "400 UNKNOWN COMMAND"); }
    }

    close(cfd);
    log_msg("INFO", "Baglanti kapandi: %s:%d", ip, port);
    return NULL;
}

void run_server(int port)
{
    log_fp = fopen(LOG_FILE, "a");
    mkdir(SERVER_ROOT, 0755);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) { perror("socket"); exit(EXIT_FAILURE); }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); exit(EXIT_FAILURE);
    }
    if (listen(server_fd, BACKLOG) < 0) {
        perror("listen"); exit(EXIT_FAILURE);
    }

    log_msg("INFO", "Sunucu basladi — port %d", port);
    signal(SIGPIPE, SIG_IGN);

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t addrlen = sizeof(client_addr);
        int cfd = accept(server_fd, (struct sockaddr *)&client_addr, &addrlen);
        if (cfd < 0) { log_msg("ERROR", "accept: %s", strerror(errno)); continue; }

        client_ctx_t *ctx = malloc(sizeof(client_ctx_t));
        if (!ctx) { close(cfd); continue; }
        ctx->client_fd   = cfd;
        ctx->client_port = ntohs(client_addr.sin_port);
        inet_ntop(AF_INET, &client_addr.sin_addr, ctx->client_ip, INET_ADDRSTRLEN);

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_handler, ctx) != 0) {
            log_msg("ERROR", "Thread olusturulamadi");
            free(ctx); close(cfd);
        } else {
            pthread_detach(tid);
        }
    }
    fclose(log_fp);
    close(server_fd);
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    if (argc >= 2) port = atoi(argv[1]);
    run_server(port);
    return 0;
}
