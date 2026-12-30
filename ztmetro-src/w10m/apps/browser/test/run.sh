#!/bin/bash
# test/run.sh: the tests of Browser+, on the computer that builds it
cd "$(dirname "$0")"; SDK=/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk; o=$(mktemp -d)
sed -n '/^\/\/ ---- UTF-8/,/^\/\/ ---- files/p' ../../common/files.hpp > $o/utf.inc  # the part of files.hpp that needs no Windows
grep -v 'include "files.hpp"' ../address.hpp > $o/address.inc
clang++ -isysroot $SDK -std=c++20 -O1 -fsanitize=undefined -fsanitize-trap=undefined -Wall -Wno-pragma-once-outside-header -I../../common -I$o -o $o/t address_test.cpp && $o/t; r=$?; rm -rf $o; exit $r
