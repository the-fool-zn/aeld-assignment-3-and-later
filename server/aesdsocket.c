#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <syslog.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#define PORT 9000
#define DATA_FILE "/var/tmp/aesdsocketdata"
#define BACKLOG 10
#define RECV_CHUNK 1024
#define SEND_CHUNK 4096
static volatile sig_atomic_t caught_signal = 0;
static int listen_fd = -1;
static void signal_handler(int sig) { caught_signal = sig; }
static int send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n < 0) { if (errno == EINTR) continue; return -1; }
        if (n == 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}
static int send_file_to_client(int client_fd) {
    int fd = open(DATA_FILE, O_RDONLY);
    if (fd < 0) return -1;
    char buf[SEND_CHUNK];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        if (send_all(client_fd, buf, (size_t)n) != 0) { close(fd); return -1; }
    }
    close(fd);
    return 0;
}
int main(int argc, char *argv[]) {
    int daemon_mode = 0;
    if (argc == 2 && strcmp(argv[1], "-d") == 0) daemon_mode = 1;
    else if (argc > 1) { fprintf(stderr, "Usage: %s [-d]\n", argv[0]); return -1; }
    openlog("aesdsocket", LOG_PID, LOG_USER);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) != 0 || sigaction(SIGTERM, &sa, NULL) != 0) {
        syslog(LOG_ERR, "sigaction failed: %s", strerror(errno));
        return -1;
    }
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) { syslog(LOG_ERR, "socket failed: %s", strerror(errno)); return -1; }
    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);
    if (bind(listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        syslog(LOG_ERR, "bind failed: %s", strerror(errno));
        close(listen_fd); return -1;
    }
    if (listen(listen_fd, BACKLOG) != 0) {
        syslog(LOG_ERR, "listen failed: %s", strerror(errno));
        close(listen_fd); return -1;
    }
    if (daemon_mode) {
        if (daemon(0, 0) != 0) { syslog(LOG_ERR, "daemon failed: %s", strerror(errno)); close(listen_fd); return -1; }
    }
    while (!caught_signal) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(listen_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR && caught_signal) break;
            if (errno == EINTR) continue;
            syslog(LOG_ERR, "accept failed: %s", strerror(errno));
            continue;
        }
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip));
        syslog(LOG_DEBUG, "Accepted connection from %s", ip);
        char *packet = NULL; size_t packet_len = 0, packet_cap = 0;
        char recvbuf[RECV_CHUNK];
        int client_done = 0;
        while (!client_done && !caught_signal) {
            ssize_t n = recv(client_fd, recvbuf, sizeof(recvbuf), 0);
            if (n < 0) { if (errno == EINTR) { if (caught_signal) break; else continue; } break; }
            if (n == 0) break;
            for (ssize_t i = 0; i < n; i++) {
                if (packet_len + 1 > packet_cap) {
                    size_t ncap = packet_cap ? packet_cap * 2 : 1024;
                    char *np = realloc(packet, ncap);
                    if (!np) { syslog(LOG_ERR, "realloc failed"); free(packet); packet = NULL; client_done = 1; break; }
                    packet = np; packet_cap = ncap;
                }
                packet[packet_len++] = recvbuf[i];
                if (recvbuf[i] == '\n') {
                    int dfd = open(DATA_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
                    if (dfd >= 0) {
                        size_t off = 0;
                        while (off < packet_len) {
                            ssize_t w = write(dfd, packet + off, packet_len - off);
                            if (w < 0) { if (errno == EINTR) continue; break; }
                            off += (size_t)w;
                        }
                        close(dfd);
                    }
                    send_file_to_client(client_fd);
                    packet_len = 0;
                }
            }
        }
        free(packet);
        syslog(LOG_DEBUG, "Closed connection from %s", ip);
        close(client_fd);
    }
    if (caught_signal) syslog(LOG_DEBUG, "Caught signal, exiting");
    if (listen_fd >= 0) close(listen_fd);
    unlink(DATA_FILE);
    closelog();
    return 0;
}
