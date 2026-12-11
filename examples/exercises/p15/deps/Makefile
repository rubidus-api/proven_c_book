# 참고 답안: 의존은 컴파일러가 받아 적고, test 는 짓고 나서 결과를 정답과 견준다.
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
