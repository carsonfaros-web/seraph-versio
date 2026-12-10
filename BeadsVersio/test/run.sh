#!/bin/sh
# Builds and runs the host tests twice: optimised, and with address and undefined-behaviour sanitizers.
# -include cstdio: Beads prints a debug line in test builds (wavetable_granular_player.h) without including it.
set -e
cd "$(dirname "$0")/.."
SRC="test/host_test.cpp beads/dsp/delay_clock.cc beads/dsp/delay_controller.cc beads/dsp/mu_law.cc beads/dsp/processor.cc beads/dsp/synth.cc beads/dsp/trigger_generator.cc beads/gain_control.cc beads/resources.cc stmlib/dsp/units.cc stmlib/utils/random.cc"
g++ -std=c++14 -O2 -DTEST -include cstdio -I. -w -o /tmp/bv_test $SRC
/tmp/bv_test
g++ -std=c++14 -O1 -g -DTEST -include cstdio -I. -w -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/bv_test_san $SRC
/tmp/bv_test_san > /tmp/bv_san.txt && echo "sanitizer run: $(tail -1 /tmp/bv_san.txt)"
