#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>

#define PORT 9090

int main(int argc, char *argv[]) {

    int sock = socket(AF_INET, SOCK_STREAM, 0);

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    connect(sock, (struct sockaddr*)&addr, sizeof(addr));

    char buffer[256];
    sprintf(buffer, "%s %s %s", argv[1], argv[2], argv[3]);

    send(sock, buffer, strlen(buffer), 0);

    int n = recv(sock, buffer, sizeof(buffer), 0);
    buffer[n] = '\0';

    printf("Response: %s\n", buffer);

    close(sock);
}
