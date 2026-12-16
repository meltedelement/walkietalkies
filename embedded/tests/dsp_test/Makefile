# Runs on a laptop, not the board: compiles the real src/audio/dsp.c.
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I ../../walkie/include

dsp_test: test.c ../../walkie/src/audio/dsp.c
	$(CC) $(CFLAGS) -o $@ $^ -lm

test: dsp_test
	./dsp_test

clean:
	rm -f dsp_test
.PHONY: test clean
