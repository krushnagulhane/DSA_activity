CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -O2
SRCS = main.c game.c

ifeq ($(OS),Windows_NT)
TARGET = freedox.exe
CLI_TARGET = freedox_cli.exe
GUI_LIBS = -lgdi32 -luser32 -lmsimg32 -lm -mwindows
CLI_LIBS = -lm
RM_CMD = del /Q
else
TARGET = freedox
CLI_TARGET = freedox_cli
GUI_LIBS = -lm
CLI_LIBS = -lm
RM_CMD = rm -f
endif

all: $(TARGET)

$(TARGET): $(SRCS) freedox.h
	$(CC) $(CFLAGS) -o $(TARGET) $(SRCS) $(GUI_LIBS)

cli: $(SRCS) freedox.h
	$(CC) $(CFLAGS) -DFREEDOX_CLI -o $(CLI_TARGET) $(SRCS) $(CLI_LIBS)

run: $(TARGET)
ifeq ($(OS),Windows_NT)
	.\$(TARGET)
else
	./$(TARGET)
endif

clean:
ifeq ($(OS),Windows_NT)
	@if exist $(TARGET) $(RM_CMD) $(TARGET)
	@if exist $(CLI_TARGET) $(RM_CMD) $(CLI_TARGET)
else
	$(RM_CMD) $(TARGET) $(CLI_TARGET)
endif

.PHONY: all cli run clean
