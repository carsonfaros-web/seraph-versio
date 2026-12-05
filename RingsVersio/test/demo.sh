#!/bin/sh
# Renders test/rings_demo.wav with the firmware's own panel and DSP code.
set -e
cd "$(dirname "$0")/.."
g++ -std=c++14 -O2 -DTEST -I. -w -o /tmp/rv_demo test/demo.cpp rings/dsp/part.cc rings/dsp/string_synth_part.cc \
  rings/dsp/string.cc rings/dsp/resonator.cc rings/dsp/fm_voice.cc wrap/resources.cpp stmlib/dsp/units.cc stmlib/utils/random.cc
/tmp/rv_demo "${1:-test/rings_demo.wav}"
