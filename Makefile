CC      = gcc
CFLAGS  = -Wall -Wextra -g -pthread
TARGETS = server client

.PHONY: all clean

all: $(TARGETS)

server: server.c server.h
	$(CC) $(CFLAGS) -o server server.c

client: client.c
	$(CC) $(CFLAGS) -o client client.c

clean:
	rm -f $(TARGETS)
	rm -rf server_files
	rm -f server.log
