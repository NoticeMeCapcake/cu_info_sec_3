CC = gcc
CFLAGS = -Wall -Wextra -std=c99
LIBS = -lcap

TARGET = container
SOURCE = container.c

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CC) $(CFLAGS) -o $(TARGET) $(SOURCE) $(LIBS)

clean:
	rm -f $(TARGET)

install:
	sudo apt-get install libcap-dev

.PHONY: all clean install