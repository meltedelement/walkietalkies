# control_sim

Runs the real `control_task.c` on a laptop with a fake clock, fake PTT button
and recording stubs for the audio and radio calls. It checks the control
behaviours in the definition of done (debounce, IDLE/TX/IDLE, mute, LED,
commands, status). It does **not** replace the hardware demo: the row is only
done when it is shown on the boards.

    cd embedded/tests/control_sim && make test
