CC      := gcc
CFLAGS  := -Wall -Wextra -O2 $(shell pkg-config --cflags sdl3 sdl3-image)
LDFLAGS := $(shell pkg-config --libs sdl3 sdl3-image)

TARGET  := chip8
SRC     := chip8_interpreter.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

clean:
	rm -f $(TARGET)

.PHONY: all clean
