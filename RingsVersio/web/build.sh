#!/bin/sh
# Builds the browser demo: the firmware's panel.h and Rings DSP compiled to WebAssembly with clang (no Emscripten),
# embedded in page.html. Output: web/index.html, one self-contained page.
set -e
cd "$(dirname "$0")"
R=..
mkdir -p obj
for s in rings_web.cpp $R/rings/dsp/part.cc $R/rings/dsp/string_synth_part.cc $R/rings/dsp/string.cc $R/rings/dsp/resonator.cc \
         $R/rings/dsp/fm_voice.cc $R/wrap/resources.cpp $R/stmlib/dsp/units.cc $R/stmlib/utils/random.cc; do
  clang++ --target=wasm32 -std=c++14 -O2 -ffreestanding -fno-exceptions -fno-rtti -nostdlibinc -isystem shim \
    -isystem "$(clang -print-resource-dir)/include" -I$R -DTEST -w -c $s -o obj/$(basename $s).o
done
wasm-ld --no-entry --allow-undefined --strip-all -O2 --export=__wasm_call_ctors --initial-memory=2097152 -o obj/rings.wasm obj/*.o
python3 -c "import base64;p=open('page.html').read();w=base64.b64encode(open('obj/rings.wasm','rb').read()).decode();open('index.html','w').write(p.replace('__WASM_BASE64__',w))"
echo "web/index.html written"
