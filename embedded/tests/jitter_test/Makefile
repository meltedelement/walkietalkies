# Runs on a laptop, not the board: compiles the real src/audio/jitter_buffer.c
# against a stand-in FreeRTOS queue.
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I stubs -I ../../walkie/include

jitter_test: test.c ../../walkie/src/audio/jitter_buffer.c
	$(CC) $(CFLAGS) -o $@ $^

test: jitter_test
	./jitter_test

clean:
	rm -f jitter_test
.PHONY: test clean
