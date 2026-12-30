#!/bin/bash
# test/run.sh: the tests of Notes+, on the computer that builds it
cd "$(dirname "$0")"; SDK=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk; o=$(mktemp -d)
sed -n '/^\/\/ ---- UTF-8/,/^\/\/ ---- files/p' ../../common/files.hpp > $o/utf.inc  # the part of files.hpp that needs no Windows
clang++ -isysroot $SDK -std=c++20 -O1 -fsanitize=undefined -fsanitize-trap=undefined -Wall -I../../common -I$o -o $o/text_test text_test.cpp -liconv && $o/text_test; r=$?; rm -rf $o; exit $r
