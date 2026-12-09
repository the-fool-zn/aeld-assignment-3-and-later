CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Werror -g
TARGET = aesdsocket
all: default
default: $(TARGET)
$(TARGET): aesdsocket.c
	$(CC) $(CFLAGS) -o $@ $^
clean:
	rm -f $(TARGET) *.o
