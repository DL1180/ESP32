# This file was automatically generated for projects
# without default 'CMakeLists.txt' file.

FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.*)
INCLUDE DIR ${CMAKE_SOURCE_DIR}/components/
idf_component_register(SRCS ${app_sources})
