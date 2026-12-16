# Host-side simulation of the control task. Not an ESP build: it compiles the
# real src/control/control_task.c and arbiter.c against stub FreeRTOS headers.
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I stubs -I ../../walkie/include

sim: sim.c ../../walkie/src/control/control_task.c ../../walkie/src/control/arbiter.c
	$(CC) $(CFLAGS) -o $@ $^

test: sim
	./sim

clean:
	rm -f sim
.PHONY: test clean
