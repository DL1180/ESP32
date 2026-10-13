#!/bin/bash

for dir in components/*/ ; do
    name=$(basename "$dir")
    cmake="$dir/CMakeLists.txt"

    echo "Generating $cmake"

    # Collect all .c files
    SRCS=$(find "$dir" -maxdepth 1 -name "*.c" -printf "\"%f\" ")

    cat <<EOF > "$cmake"
idf_component_register(
    SRCS $SRCS
    INCLUDE_DIRS "."
    REQUIRES
)
EOF
done
