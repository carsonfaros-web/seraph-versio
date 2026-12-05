#!/bin/sh
# Builds and runs the host tests twice: optimised (timing) and with sanitizers.
set -e
cd "$(dirname "$0")/.."
SRC="test/host_test.cpp rings/dsp/part.cc rings/dsp/string_synth_part.cc rings/dsp/string.cc rings/dsp/resonator.cc rings/dsp/fm_voice.cc rings/resources.cc stmlib/dsp/units.cc stmlib/utils/random.cc"
g++ -std=c++14 -O2 -DTEST -I. -Wall -Wextra -Wno-unused-parameter -Wno-unused-local-typedefs -o /tmp/rv_test $SRC
/tmp/rv_test
g++ -std=c++14 -O1 -g -DTEST -I. -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/rv_test_san $SRC
/tmp/rv_test_san > /tmp/rv_san.txt && echo "sanitizer run: $(tail -1 /tmp/rv_san.txt)"
