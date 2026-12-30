#!/bin/bash
# test/run.sh: the camera's tests, on the computer that builds it
cd "$(dirname "$0")"; SDK=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk; o=$(mktemp -d)
clang++ -isysroot $SDK -std=c++20 -O2 -fsanitize=undefined -fsanitize-trap=undefined -Wall -I../../common -o $o/picture picture.cpp && $o/picture; r=$?; rm -rf $o; exit $r
