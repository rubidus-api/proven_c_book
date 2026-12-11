# Reference answer: the compiler writes down the dependencies, and test builds then compares the output with the expected answer.
CC     ?= cc
CFLAGS  = -std=c23 -Wall -Wextra -Werror -MMD -MP
OBJS    = main.o greet.o

app: $(OBJS)
	$(CC) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

test: app
	./app > got.txt
	diff -u expected.txt got.txt

clean:
	rm -f app got.txt $(OBJS) $(OBJS:.o=.d)

.PHONY: test clean
-include $(OBJS:.o=.d)
