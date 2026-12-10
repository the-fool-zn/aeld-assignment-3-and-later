CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Werror -g -pthread
LDLIBS = -pthread
TARGET = aesdsocket
all: default
default: $(TARGET)
$(TARGET): aesdsocket.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)
clean:
	rm -f $(TARGET) *.o
