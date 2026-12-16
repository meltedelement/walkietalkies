# Host-side simulation of the control task. Not an ESP build: it compiles the
# real src/control/control_task.c and arbiter.c against stub FreeRTOS headers.
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I stubs -I ../../walkie/include

SRC = sim.c ../../walkie/src/control/control_task.c ../../walkie/src/control/arbiter.c

sim: $(SRC)
	$(CC) $(CFLAGS) -o $@ $^

# The same task built as board B (-DBOARD_IS_B), with its own scenarios.
sim_b: $(SRC)
	$(CC) $(CFLAGS) -DBOARD_IS_B -o $@ $^

test: sim sim_b
	./sim
	./sim_b

clean:
	rm -f sim sim_b
.PHONY: test clean
