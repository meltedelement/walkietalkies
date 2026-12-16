# arbiter_sim

Tests `arbiter.c` (who may talk) with two boards joined by a link that delays
every message by 5 to 40 ms, so requests and answers cross in flight the way
they will over BLE. Covers each row of the definition of done in
`docs/talk-arbitration.md` that does not need hardware, plus 20 random
5-minute runs that check there is never more than one talker and the floor
never gets stuck.

    cd embedded/tests/arbiter_sim && make test

The rows are only done when shown on two boards.
