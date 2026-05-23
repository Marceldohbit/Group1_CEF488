#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#define MAX_EVENTS 10
#define BUFFER_SIZE 256

void print_timestamp() {
    time_t now = time(NULL);
    printf("[%s] ", ctime(&now));
}

int main() {

    int fd1, fd2, fd3;
    int alert_fd, control_fd;
    int epfd;

    struct epoll_event ev, events[MAX_EVENTS];
    char buffer[BUFFER_SIZE];

    // =============================
    // OPEN MAIN FIFOS
    // =============================
    fd1 = open("/tmp/fifo1", O_RDONLY | O_NONBLOCK);
    fd2 = open("/tmp/fifo2", O_RDONLY | O_NONBLOCK);
    fd3 = open("/tmp/fifo3", O_RDONLY | O_NONBLOCK);

    if (fd1 < 0 || fd2 < 0 || fd3 < 0) {
        perror("Error opening FIFOs");
        exit(EXIT_FAILURE);
    }

    // ALERT FIFO
    alert_fd = open("/tmp/alert_fifo", O_RDWR | O_NONBLOCK);
    if (alert_fd < 0) {
        perror("Error opening alert FIFO");
        exit(EXIT_FAILURE);
    }

    // CONTROL FIFO
    control_fd = open("/tmp/control", O_RDONLY | O_NONBLOCK);
    if (control_fd < 0) {
        perror("Error opening control FIFO");
        exit(EXIT_FAILURE);
    }

    // CREATE EPOLL
    epfd = epoll_create1(0);
    if (epfd < 0) {
        perror("epoll failed");
        exit(EXIT_FAILURE);
    }

    // ADD MAIN FIFOS
    ev.events = EPOLLIN | EPOLLET;

    ev.data.fd = fd1;
    epoll_ctl(epfd, EPOLL_CTL_ADD, fd1, &ev);

    ev.data.fd = fd2;
    epoll_ctl(epfd, EPOLL_CTL_ADD, fd2, &ev);

    ev.data.fd = fd3;
    epoll_ctl(epfd, EPOLL_CTL_ADD, fd3, &ev);

    // ADD CONTROL FIFO
    ev.data.fd = control_fd;
    epoll_ctl(epfd, EPOLL_CTL_ADD, control_fd, &ev);

    printf("Server started...\n");

    // =============================
    // MAIN LOOP
    // =============================
    while (1) {

        int n = epoll_wait(epfd, events, MAX_EVENTS, -1);

        for (int i = 0; i < n; i++) {

            int fd = events[i].data.fd;

            // =============================
            // CONTROL FIFO
            // =============================
            if (fd == control_fd) {

                int bytes = read(fd, buffer, BUFFER_SIZE - 1);

                if (bytes > 0) {
                    buffer[bytes] = '\0';

                    printf("Control: %s\n", buffer);

                    if (strncmp(buffer, "ADD", 3) == 0) {

                        char path[BUFFER_SIZE];
                        sscanf(buffer, "ADD %s", path);

                        int new_fd = open(path, O_RDONLY | O_NONBLOCK);

                        if (new_fd < 0) {
                            perror("Open new FIFO failed");
                        } else {
                            ev.events = EPOLLIN | EPOLLET;
                            ev.data.fd = new_fd;

                            epoll_ctl(epfd, EPOLL_CTL_ADD, new_fd, &ev);

                            printf("Added FIFO: %s\n", path);
                        }
                    }
                }
                continue;
            }

            // =============================
            // NORMAL FIFOS
            // =============================
            while (1) {

                int bytes = read(fd, buffer, BUFFER_SIZE - 1);

                if (bytes > 0) {

                    buffer[bytes] = '\0';

                    print_timestamp();
                    printf("Received: %s\n", buffer);

                    if (strncmp(buffer, "CRITICAL", 8) == 0) {
                        write(alert_fd, buffer, strlen(buffer));
                    }

                } else if (bytes == 0) {
                    printf("FIFO closed (fd=%d)\n", fd);

                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                    break;

                } else {
                    if (errno == EAGAIN) break;
                    perror("read error");
                    break;
                }
            }
        }
    }

    return 0;
}
