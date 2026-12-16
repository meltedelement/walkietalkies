# Compiles the real audio files, not copies
set(AUDIO "../../../walkie/src/audio")
idf_component_register(SRCS "main.c" "${AUDIO}/mic.c" "${AUDIO}/dsp.c" "${AUDIO}/speaker.c"
                       INCLUDE_DIRS "../../../walkie/include")
