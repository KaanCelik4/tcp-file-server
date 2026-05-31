#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>

#define BUFFER_SIZE   4096
#define MAX_PATH_LEN  512
#define DEFAULT_PORT  8080
#define DEFAULT_HOST  "127.0.0.1"

static int recv_line(int fd, char *buf, int maxlen)
{
    int i = 0;
    char c;
    while (i < maxlen - 1) {
        ssize_t n = recv(fd, &c, 1, 0);
        if (n <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[i++] = c;
    }
    buf[i] = '\0';
    return i;
}

static void send_line(int fd, const char *msg)
{
    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s\n", msg);
    send(fd, buf, strlen(buf), 0);
}

static void cmd_list(int fd)
{
    send_line(fd, "LIST");
    char line[BUFFER_SIZE];
    recv_line(fd, line, sizeof(line));
    if (strncmp(line, "200", 3) != 0) { printf("Hata: %s\n", line); return; }
    printf("\n-- Sunucudaki Dosyalar --\n");
    int count = 0;
    while (1) {
        recv_line(fd, line, sizeof(line));
        if (strcmp(line, "END") == 0) break;
        printf("  %s\n", line);
        count++;
    }
    if (count == 0) printf("  (bos dizin)\n");
    printf("------------------------\n\n");
}

static void cmd_get(int fd, const char *filename)
{
    char cmd[MAX_PATH_LEN + 8];
    snprintf(cmd, sizeof(cmd), "GET %s", filename);
    send_line(fd, cmd);

    char resp[BUFFER_SIZE];
    recv_line(fd, resp, sizeof(resp));
    if (strncmp(resp, "200", 3) != 0) { printf("Hata: %s\n", resp); return; }

    long filesize = 0;
    char *sp = strrchr(resp, ' ');
    if (sp) filesize = atol(sp + 1);

    int out_fd = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) { perror("dosya olusturulamadi"); return; }

    char    buf[BUFFER_SIZE];
    long    remaining = filesize;
    long    total     = 0;
    clock_t t_start   = clock();

    while (remaining > 0) {
        ssize_t to_recv = (remaining < (long)sizeof(buf)) ? remaining : (long)sizeof(buf);
        ssize_t n = recv(fd, buf, to_recv, 0);
        if (n <= 0) break;
        write(out_fd, buf, n);
        total     += n;
        remaining -= n;
    }
    close(out_fd);

    double elapsed = (double)(clock() - t_start) / CLOCKS_PER_SEC;
    printf("'%s' indirildi: %ld bytes", filename, total);
    if (elapsed > 0) printf(", %.1f KB/s", (total / 1024.0) / elapsed);
    printf("\n");
}

static void cmd_put(int fd, const char *filename)
{
    struct stat st;
    if (stat(filename, &st) != 0 || !S_ISREG(st.st_mode)) {
        fprintf(stderr, "Dosya bulunamadi: %s\n", filename);
        return;
    }

    const char *basename = strrchr(filename, '/');
    basename = basename ? basename + 1 : filename;

    char cmd[MAX_PATH_LEN + 8];
    snprintf(cmd, sizeof(cmd), "PUT %s", basename);
    send_line(fd, cmd);

    char resp[BUFFER_SIZE];
    recv_line(fd, resp, sizeof(resp));
    if (strncmp(resp, "100", 3) != 0) { printf("Hata: %s\n", resp); return; }

    char sizebuf[32];
    snprintf(sizebuf, sizeof(sizebuf), "%ld", (long)st.st_size);
    send_line(fd, sizebuf);

    recv_line(fd, resp, sizeof(resp));
    if (strncmp(resp, "200", 3) != 0) { printf("Hata: %s\n", resp); return; }

    int in_fd = open(filename, O_RDONLY);
    if (in_fd < 0) { perror("open"); return; }

    char    buf[BUFFER_SIZE];
    long    total   = 0;
    ssize_t n;
    clock_t t_start = clock();

    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        ssize_t sent = 0;
        while (sent < n) {
            ssize_t w = send(fd, buf + sent, n - sent, 0);
            if (w <= 0) goto put_done;
            sent  += w;
            total += w;
        }
    }
put_done:
    close(in_fd);
    recv_line(fd, resp, sizeof(resp));

    double elapsed = (double)(clock() - t_start) / CLOCKS_PER_SEC;
    printf("'%s' yuklendi: %ld bytes", basename, total);
    if (elapsed > 0) printf(", %.1f KB/s", (total / 1024.0) / elapsed);
    printf("\n");
}

int main(int argc, char *argv[])
{
    const char *host = DEFAULT_HOST;
    int         port = DEFAULT_PORT;
    if (argc >= 2) host = argv[1];
    if (argc >= 3) port = atoi(argv[2]);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return EXIT_FAILURE; }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Gecersiz adres: %s\n", host);
        return EXIT_FAILURE;
    }
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        return EXIT_FAILURE;
    }

    printf("Baglandi: %s:%d\n", host, port);
    printf("Komutlar: LIST | GET <dosya> | PUT <dosya> | QUIT\n\n");

    char line[BUFFER_SIZE];
    while (1) {
        printf("tcp-fs> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;
        line[strcspn(line, "\r\n")] = '\0';
        if (strlen(line) == 0) continue;

        char cmd[64] = {0}, arg[MAX_PATH_LEN] = {0};
        sscanf(line, "%63s %511s", cmd, arg);

        if      (strcasecmp(cmd, "LIST") == 0) { cmd_list(fd); }
        else if (strcasecmp(cmd, "GET")  == 0) {
            if (arg[0] == '\0') puts("Kullanim: GET <dosya>");
            else cmd_get(fd, arg);
        }
        else if (strcasecmp(cmd, "PUT")  == 0) {
            if (arg[0] == '\0') puts("Kullanim: PUT <dosya>");
            else cmd_put(fd, arg);
        }
        else if (strcasecmp(cmd, "QUIT") == 0 || strcasecmp(cmd, "EXIT") == 0) {
            send_line(fd, "QUIT");
            char resp[BUFFER_SIZE];
            recv_line(fd, resp, sizeof(resp));
            printf("%s\n", resp);
            break;
        }
        else { printf("Bilinmeyen komut: %s\n", cmd); }
    }

    close(fd);
    return 0;
}
