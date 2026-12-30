#!/usr/bin/env bash
# The graphics tests are built with the others (../build.sh); this builds all of them for the graphics directory.
HERE="$(cd "$(dirname "$0")" && pwd)"
DIR="${DIR:-/data/local/tmp/gfx}" exec "$HERE/../build.sh" "$@"
