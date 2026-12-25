#!/bin/sh
# Runs the native build of a tool in place of the .exe a cross build made
tool=$(basename "$1" .exe)
shift
exec "${HOST_TOOLS_DIR:-$(dirname "$0")/../../build/host-tools}/$tool" "$@"
