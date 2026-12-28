#!/bin/sh
# Compiler launcher: runs the clang named first in place of the compiler of the build
clang=$1
shift 2
exec "$clang" "$@"
