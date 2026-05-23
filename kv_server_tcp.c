#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>

#define PORT 9090

char store[100][2][100];
int count = 0;

void handle_client(int client) {
    char buffer[256];

    int n = recv(client, buffer, sizeof(buffer), 0);
    if (n <= 0) return;

    buffer[n] = '\0';

    char cmd[10], key[50], value[50];
    sscanf(buffer, "%s %s %s", cmd, key, value);

    if (strcmp(cmd, "SET") == 0) {
        strcpy(store[count][0], key);
        strcpy(store[count][1], value);
        count++;
        send(client, "OK\n", 3, 0);
    }
    else if (strcmp(cmd, "GET") == 0) {
        for (int i = 0; i < count; i++) {
            if (strcmp(store[i][0], key) == 0) {
                send(client, store[i][1], strlen(store[i][1]), 0);
                return;
            }
        }
        send(client, "NOT FOUND\n", 10, 0);
    }
    else if (strcmp(cmd, "DEL") == 0) {
        for (int i = 0; i < count; i++) {
            if (strcmp(store[i][0], key) == 0) {
                strcpy(store[i][0], "");
                strcpy(store[i][1], "");
                send(client, "DELETED\n", 8, 0);
                return;
            }
        }
        send(client, "NOT FOUND\n", 10, 0);
    }
}

int main() {
    int server = socket(AF_INET, SOCK_STREAM, 0);

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(server, (struct sockaddr*)&addr, sizeof(addr));
    listen(server, 5);

    printf("TCP Server running...\n");

    while (1) {
        int client = accept(server, NULL, NULL);
        handle_client(client);
        close(client);
    }
}
