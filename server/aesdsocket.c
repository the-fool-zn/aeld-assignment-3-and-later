#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <syslog.h>
#include <time.h>
#include <pthread.h>
#include <sys/queue.h>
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
static pthread_mutex_t file_mutex = PTHREAD_MUTEX_INITIALIZER;
static void signal_handler(int sig) { caught_signal = sig; }
struct thread_data {
    pthread_t tid;
    int client_fd;
    int complete;
    SLIST_ENTRY(thread_data) entries;
};
static SLIST_HEAD(slisthead, thread_data) head = SLIST_HEAD_INITIALIZER(head);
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
/* Called with file_mutex held */
static int send_file_locked(int client_fd) {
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
static void timer_handler(union sigval sv) {
    (void)sv;
    char ts[128];
    time_t t = time(NULL);
    struct tm tmv;
    localtime_r(&t, &tmv);
    if (strftime(ts, sizeof(ts), "timestamp:%a, %d %b %Y %H:%M:%S %z\n", &tmv) == 0) return;
    pthread_mutex_lock(&file_mutex);
    int fd = open(DATA_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        size_t len = strlen(ts), off = 0;
        while (off < len) { ssize_t w = write(fd, ts + off, len - off); if (w < 0) { if (errno == EINTR) continue; break; } off += (size_t)w; }
        close(fd);
    }
    pthread_mutex_unlock(&file_mutex);
}
static void *connection_thread(void *arg) {
    struct thread_data *td = arg;
    int client_fd = td->client_fd;
    char *packet = NULL; size_t packet_len = 0, packet_cap = 0;
    char recvbuf[RECV_CHUNK];
    while (!caught_signal) {
        ssize_t n = recv(client_fd, recvbuf, sizeof(recvbuf), 0);
        if (n < 0) { if (errno == EINTR) { if (caught_signal) break; else continue; } break; }
        if (n == 0) break;
        for (ssize_t i = 0; i < n; i++) {
            if (packet_len + 1 > packet_cap) {
                size_t ncap = packet_cap ? packet_cap * 2 : 1024;
                char *np = realloc(packet, ncap);
                if (!np) { free(packet); packet = NULL; goto done; }
                packet = np; packet_cap = ncap;
            }
            packet[packet_len++] = recvbuf[i];
            if (recvbuf[i] == '\n') {
                pthread_mutex_lock(&file_mutex);
                int dfd = open(DATA_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
                if (dfd >= 0) {
                    size_t off = 0;
                    while (off < packet_len) { ssize_t w = write(dfd, packet + off, packet_len - off); if (w < 0) { if (errno == EINTR) continue; break; } off += (size_t)w; }
                    close(dfd);
                }
                send_file_locked(client_fd);
                pthread_mutex_unlock(&file_mutex);
                packet_len = 0;
            }
        }
    }
done:
    free(packet);
    close(client_fd);
    td->complete = 1;
    return NULL;
}
int main(int argc, char *argv[]) {
    int daemon_mode = 0;
    if (argc == 2 && strcmp(argv[1], "-d") == 0) daemon_mode = 1;
    else if (argc > 1) { fprintf(stderr, "Usage: %s [-d]\n", argv[0]); return -1; }
    openlog("aesdsocket", LOG_PID, LOG_USER);
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler; sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) != 0 || sigaction(SIGTERM, &sa, NULL) != 0) { syslog(LOG_ERR, "sigaction failed: %s", strerror(errno)); return -1; }
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) { syslog(LOG_ERR, "socket failed: %s", strerror(errno)); return -1; }
    int opt = 1; setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr; memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(PORT);
    if (bind(listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) { syslog(LOG_ERR, "bind failed: %s", strerror(errno)); close(listen_fd); return -1; }
    if (listen(listen_fd, BACKLOG) != 0) { syslog(LOG_ERR, "listen failed: %s", strerror(errno)); close(listen_fd); return -1; }
    if (daemon_mode) { if (daemon(0, 0) != 0) { syslog(LOG_ERR, "daemon failed: %s", strerror(errno)); close(listen_fd); return -1; } }
    /* Timer AFTER daemon() so it lives in the daemon */
    timer_t timerid;
    struct sigevent sev; memset(&sev, 0, sizeof(sev));
    sev.sigev_notify = SIGEV_THREAD; sev.sigev_notify_function = timer_handler; sev.sigev_value.sival_ptr = &timerid;
    if (timer_create(CLOCK_REALTIME, &sev, &timerid) != 0) { syslog(LOG_ERR, "timer_create failed: %s", strerror(errno)); }
    else {
        struct itimerspec its; its.it_value.tv_sec = 10; its.it_value.tv_nsec = 0; its.it_interval.tv_sec = 10; its.it_interval.tv_nsec = 0;
        timer_settime(timerid, 0, &its, NULL);
    }
    while (!caught_signal) {
        struct sockaddr_in client_addr; socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(listen_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) { if (errno == EINTR && caught_signal) break; if (errno == EINTR) continue; syslog(LOG_ERR, "accept failed: %s", strerror(errno)); continue; }
        char ip[INET_ADDRSTRLEN]; inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip));
        syslog(LOG_DEBUG, "Accepted connection from %s", ip);
        struct thread_data *td = malloc(sizeof(*td));
        if (!td) { close(client_fd); continue; }
        td->client_fd = client_fd; td->complete = 0;
        if (pthread_create(&td->tid, NULL, connection_thread, td) != 0) { syslog(LOG_ERR, "pthread_create failed"); free(td); close(client_fd); continue; }
        SLIST_INSERT_HEAD(&head, td, entries);
        /* Join/free only completed threads, after starting the next one */
        struct thread_data *e = SLIST_FIRST(&head), *tmp;
        while (e != NULL) { tmp = SLIST_NEXT(e, entries); if (e->complete) { pthread_join(e->tid, NULL); SLIST_REMOVE(&head, e, thread_data, entries); free(e); } e = tmp; }
    }
    if (listen_fd >= 0) close(listen_fd);
    timer_delete(timerid);
    /* Request exit from each thread + join all (no detached threads) */
    struct thread_data *e;
    SLIST_FOREACH(e, &head, entries) { shutdown(e->client_fd, SHUT_RDWR); }
    while (!SLIST_EMPTY(&head)) { e = SLIST_FIRST(&head); pthread_join(e->tid, NULL); SLIST_REMOVE_HEAD(&head, entries); free(e); }
    unlink(DATA_FILE);
    closelog();
    return 0;
}
