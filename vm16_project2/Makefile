CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -pedantic -O2
OBJS = hw.o proc.o sched.o os.o programs.o shell.o main.o
TARGET = vm16
HDRS = vm16.h hw.h proc.h sched.h os.h programs.h shell.h

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)
	@chmod +x $(TARGET) 2>/dev/null || true

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean

