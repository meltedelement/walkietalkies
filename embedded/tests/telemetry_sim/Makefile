# Host-side test of the MQTT buffer and JSON (src/stats/telemetry.c).
#   make test
CFLAGS = -std=c11 -Wall -Wextra -Werror -I ../control_sim/stubs -I ../../walkie/include

test_telemetry: test_telemetry.c ../../walkie/src/stats/telemetry.c
	$(CC) $(CFLAGS) -o $@ $^

test: test_telemetry
	./test_telemetry

clean:
	rm -f test_telemetry fake_board
.PHONY: test clean

# The real mqtt_task.c against a local broker (docs/mqtt.md): ./fake_board 60
fake_board: fake_board.c ../../walkie/src/stats/mqtt_task.c ../../walkie/src/stats/telemetry.c
	$(CC) -std=c11 -Wall -Wextra -Werror -I stubs -I ../../walkie/include -o $@ $^
