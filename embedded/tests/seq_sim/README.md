# seq_sim

Tests `seq_track.c`, the loss counter, on a laptop: clean runs, wraparound at
65535, single and burst loss, duplicates, a sender that restarts (with and
without a quiet gap), push-to-talk bursts with a silent gap between them, and
20 random runs checked against the true number of dropped packets.

    cd embedded/tests/seq_sim && make test

The "lost count matches when one board is switched off and on" row is only done
when shown on two boards: use `tests/espnow_ping`.
