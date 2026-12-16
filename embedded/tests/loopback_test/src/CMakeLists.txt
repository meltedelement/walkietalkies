# Compiles the real audio files, not copies
set(SRC "../../../walkie/src")
idf_component_register(SRCS "main.c"
                            "${SRC}/audio/capture_task.c" "${SRC}/audio/playback_task.c"
                            "${SRC}/audio/mic.c" "${SRC}/audio/speaker.c" "${SRC}/audio/dsp.c"
                            "${SRC}/audio/adpcm.c" "${SRC}/audio/jitter_buffer.c"
                            "${SRC}/stats/timing.c"
                       INCLUDE_DIRS "../../../walkie/include")
