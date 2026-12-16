# Host-side test of the talk arbiter (two boards joined by a delayed link).
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I ../../walkie/include

test_arbiter: test_arbiter.c ../../walkie/src/control/arbiter.c
	$(CC) $(CFLAGS) -o $@ $^

test: test_arbiter
	./test_arbiter

clean:
	rm -f test_arbiter
.PHONY: test clean
