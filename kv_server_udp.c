#include <stdio.h>
#include <string.h>
#include <arpa/inet.h>

#define PORT 9091

int main() {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);

    struct sockaddr_in addr, client;
    socklen_t len = sizeof(client);

    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(sock, (struct sockaddr*)&addr, sizeof(addr));

    char buffer[256];

    while (1) {
        int n = recvfrom(sock, buffer, sizeof(buffer), 0,
                         (struct sockaddr*)&client, &len);

        buffer[n] = '\0';
        printf("UDP Received: %s\n", buffer);

        sendto(sock, "ACK", 3, 0,
               (struct sockaddr*)&client, len);
    }
}
