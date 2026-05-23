#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <fcntl.h>

#define PORT 8080

void send_404(int client) {
    char *msg = "HTTP/1.0 404 Not Found\r\nContent-Length: 13\r\n\r\n404 Not Found";
    send(client, msg, strlen(msg), 0);
}

void handle(int client) {
    char buffer[8192];
    recv(client, buffer, sizeof(buffer), 0);

    char method[10], path[256];
    sscanf(buffer, "%s %s", method, path);

    if (strstr(path, "..")) {
        send_404(client);
        return;
    }

    char fullpath[512];
    sprintf(fullpath, "./wwwroot%s", path);

    int fd = open(fullpath, O_RDONLY);
    if (fd < 0) {
        send_404(client);
        return;
    }

    struct stat st;
    fstat(fd, &st);

    char header[256];
    sprintf(header,
        "HTTP/1.0 200 OK\r\nContent-Length: %ld\r\nContent-Type: text/html\r\n\r\n",
        st.st_size);

    send(client, header, strlen(header), 0);

    char buf[1024];
    int n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        send(client, buf, n, 0);
    }

    close(fd);
}

int main() {
    int server = socket(AF_INET, SOCK_STREAM, 0);

    int opt = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(server, (struct sockaddr*)&addr, sizeof(addr));
    listen(server, 10);

    while (1) {
        int client = accept(server, NULL, NULL);
        handle(client);
        close(client);
    }
}
