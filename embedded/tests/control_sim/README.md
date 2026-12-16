# control_sim

Runs the real `control_task.c` on a laptop with a fake clock, fake PTT button
and recording stubs for the audio and radio calls. It checks the control
behaviours in the definition of done (debounce, IDLE/TX/IDLE, mute, LED,
commands, status). It does **not** replace the hardware demo: the row is only
done when it is shown on the boards.

The same source is built twice: as board A (`sim`) and as board B
(`sim_b`, with `-DBOARD_IS_B`), each with its own scenarios. A's include B's
counters arriving over BLE and ageing; B's include sending its counters 5 times
a second, applying commands relayed by A, and asking A before it talks.

    cd embedded/tests/control_sim && make test
