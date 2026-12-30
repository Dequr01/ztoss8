#!/bin/bash
# test/run.sh: the calculator's tests, on the computer that builds it
cd "$(dirname "$0")"; SDK=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk; o=$(mktemp -d)
python3 -I num_test.py | tail -3 && clang++ -isysroot $SDK -std=c++20 -O1 -fsanitize=undefined -fsanitize-trap=undefined -Wall -I../../common -o $o/calc_test calc_test.cpp && $o/calc_test; r=$?; rm -rf $o; exit $r
