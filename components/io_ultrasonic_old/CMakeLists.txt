idf_component_register(
    SRCS "io_ultrasonic.c" 
    INCLUDE_DIRS "."
    "components/io_i2c"
    REQUIRES
    io_i2c
)
