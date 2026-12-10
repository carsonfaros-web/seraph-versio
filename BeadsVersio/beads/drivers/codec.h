// Stand-in for Beads' audio codec driver header (beads/drivers/codec.h), which needs the Beads hardware.
// New file for the Versio port: Beads' gain control (gain_control.h) only needs the frame type and block size.
// The values match Mutable's original header.
#ifndef BEADS_DRIVERS_CODEC_H_
#define BEADS_DRIVERS_CODEC_H_

#include <stddef.h>
#include <stdint.h>

namespace beads
{

const size_t kMaxCodecBlockSize = 24;

class Codec
{
  public:
    struct Frame
    {
        int32_t l;
        int32_t r;
    } __attribute__((packed, aligned(4)));
};

} // namespace beads

#endif // BEADS_DRIVERS_CODEC_H_
