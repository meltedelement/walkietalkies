# Compiles the real mic driver, not a copy
idf_component_register(SRCS "main.c" "../../../walkie/src/audio/mic.c"
                       INCLUDE_DIRS "../../../walkie/include")
