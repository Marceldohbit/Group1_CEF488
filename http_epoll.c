#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/epoll.h>

#define MAX_EVENTS 10
#define BUFFER 8192

int set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

void handle(int client) {
    char buffer[BUFFER];

    while (1) {
        int n = recv(client, buffer, sizeof(buffer) - 1, 0);

        if (n <= 0) break;

        buffer[n] = '\0';

        FILE *file = fopen("wwwroot/index.html", "r");

        if (!file) {
            char *msg =
                "HTTP/1.0 404 Not Found\r\n"
                "Content-Type: text/plain\r\n\r\n"
                "404 Not Found";
            send(client, msg, strlen(msg), 0);
            return;
        }

        char content[BUFFER];
        int len = fread(content, 1, sizeof(content), file);
        fclose(file);

        char header[BUFFER];
        sprintf(header,
            "HTTP/1.0 200 OK\r\n"
            "Content-Length: %d\r\n"
            "Content-Type: text/html\r\n\r\n",
            len);

        send(client, header, strlen(header), 0);
        send(client, content, len, 0);
        break;
    }
}

int main() {
    int server = socket(AF_INET, SOCK_STREAM, 0);

    int opt = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8080);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(server, (struct sockaddr*)&addr, sizeof(addr));
    listen(server, 10);

    set_nonblock(server);

    int epfd = epoll_create1(0);

    struct epoll_event ev, events[MAX_EVENTS];

    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = server;
    epoll_ctl(epfd, EPOLL_CTL_ADD, server, &ev);

    while (1) {
        int n = epoll_wait(epfd, events, MAX_EVENTS, -1);

        for (int i = 0; i < n; i++) {

            if (events[i].data.fd == server) {

                while (1) {
                    int client = accept(server, NULL, NULL);

                    if (client < 0) break;

                    set_nonblock(client);

                    ev.events = EPOLLIN | EPOLLET;
                    ev.data.fd = client;

                    epoll_ctl(epfd, EPOLL_CTL_ADD, client, &ev);
                }
            }
            else {
                int client = events[i].data.fd;

                handle(client);

                close(client);
            }
        }
    }
}
