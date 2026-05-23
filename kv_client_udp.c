#include <stdio.h>
#include <string.h>
#include <arpa/inet.h>

#define PORT 9091

int main(int argc, char *argv[]) {

    int sock = socket(AF_INET, SOCK_DGRAM, 0);

    struct sockaddr_in server;
    server.sin_family = AF_INET;
    server.sin_port = htons(PORT);
    inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);

    char buffer[256];
    sprintf(buffer, "%s %s %s", argv[1], argv[2], argv[3]);

    sendto(sock, buffer, strlen(buffer), 0,
           (struct sockaddr*)&server, sizeof(server));

    int n = recvfrom(sock, buffer, sizeof(buffer), 0, NULL, NULL);
    buffer[n] = '\0';

    printf("Response: %s\n", buffer);
}
