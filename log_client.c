#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>

int main(int argc, char *argv[]) {

    if (argc < 3) {
        printf("Usage: %s <fifo> <message>\n", argv[0]);
        exit(1);
    }

    int fd = open(argv[1], O_WRONLY);

    if (fd < 0) {
        perror("open");
        exit(1);
    }

    write(fd, argv[2], strlen(argv[2]));
    write(fd, "\n", 1);

    close(fd);

    printf("Sent: %s\n", argv[2]);

    return 0;
}
