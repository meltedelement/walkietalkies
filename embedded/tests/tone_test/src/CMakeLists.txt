# Compiles the real speaker driver, not a copy
idf_component_register(SRCS "main.c" "../../../walkie/src/audio/speaker.c"
                       INCLUDE_DIRS "../../../walkie/include")
