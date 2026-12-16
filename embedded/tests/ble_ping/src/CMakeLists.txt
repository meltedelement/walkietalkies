# Uses the real radio code from the main firmware, so what is tested here is
# what ships. Nothing else from walkie/src is needed.
set(WALKIE ../../../walkie/src)
idf_component_register(SRCS "main.c"
                            "${WALKIE}/radio/radio_task.c"
                            "${WALKIE}/radio/ble_link.c"
                            "${WALKIE}/radio/ctrl_link.c"
                            "${WALKIE}/radio/seq_track.c"
                            "${WALKIE}/radio/packet.c"
                            "${WALKIE}/audio/adpcm.c"
                       INCLUDE_DIRS "../../../walkie/include")
