#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define PORT 8080
#define MAX 100
#define THREADS 4
#define BUFFER 8192

int queue[MAX];
int front = 0;
int rear = 0;

pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond = PTHREAD_COND_INITIALIZER;

void handle(int client) {
    char buffer[BUFFER];

    int n = recv(client, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) return;

    buffer[n] = '\0';

    FILE *file = fopen("wwwroot/index.html", "r");

    if (file == NULL) {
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
}

void enqueue(int client) {
    pthread_mutex_lock(&lock);
    queue[rear++] = client;
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&lock);
}

int dequeue() {
    pthread_mutex_lock(&lock);

    while (front == rear) {
        pthread_cond_wait(&cond, &lock);
    }

    int client = queue[front++];
    pthread_mutex_unlock(&lock);

    return client;
}

void* worker(void* arg) {
    while (1) {
        int client = dequeue();
        handle(client);
        close(client);
    }
    return NULL;
}

int main() {
    int server = socket(AF_INET, SOCK_STREAM, 0);

    if (server < 0) {
        perror("socket error");
        exit(1);
    }

    int opt = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(server, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind error");
        exit(1);
    }

    if (listen(server, 10) < 0) {
        perror("listen error");
        exit(1);
    }

    printf("Server running on port %d...\n", PORT);

    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) {
        pthread_create(&t[i], NULL, worker, NULL);
    }

    while (1) {
        int client = accept(server, NULL, NULL);

        if (client >= 0) {
            enqueue(client);
        }
    }

    return 0;
}
