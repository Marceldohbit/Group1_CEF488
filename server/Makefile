CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -pthread
LIBS    = -lssl -lcrypto -lsqlite3 -lpthread

TARGET  = chatserver
SRCS    = server.c db.c
OBJS    = $(SRCS:.c=.o)

.PHONY: all clean certs

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

certs:
	bash gen_certs.sh

clean:
	rm -f $(OBJS) $(TARGET)
