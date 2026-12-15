# Pick up every .c file in src/ and its sub-folders (audio/, radio/, ...).
# Re-run the build (or touch this file) after adding a new .c file.
file(GLOB_RECURSE app_sources ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
idf_component_register(SRCS ${app_sources}
                       INCLUDE_DIRS "../include")
