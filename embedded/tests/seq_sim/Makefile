# Host-side test of the loss counter (src/radio/seq_track.c).
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I ../../walkie/include

test_seq: test_seq.c ../../walkie/src/radio/seq_track.c
	$(CC) $(CFLAGS) -o $@ $^

test: test_seq
	./test_seq

clean:
	rm -f test_seq
.PHONY: test clean
