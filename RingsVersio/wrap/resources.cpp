// libDaisy only compiles .cpp files: this builds Mutable Instruments rings/resources.cc unchanged, with one
// difference in where a table lives.
//
// The 128 KB internal flash is about 3.5 KB too small for Rings plus libDaisy. Rings' sine table (5121 floats,
// 20 KB) is sin(2 pi i / 4096), so instead of storing it, it is computed into RAM at start-up
// (rings::InitSineTable(), called from rv::Panel::Init()). The flash copy is renamed here so nothing uses it, and
// the linker drops it. test/host_test.cpp checks the computed table against Mutable's original, value by value.
#define lut_sine lut_sine_flash_unused
#include "rings/resources.cc"
#undef lut_sine

#include <cmath>

namespace rings
{
float lut_sine[LUT_SINE_SIZE];

void InitSineTable()
{
    for(int i = 0; i < LUT_SINE_SIZE; i++)
        lut_sine[i] = (float)std::sin(2.0 * M_PI * (double)i / 4096.0);
}
} // namespace rings
