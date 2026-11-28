/* The block flag of each encoder mode, which no libvorbis API returns: read from its codec setup (lib/codec_internal.h,
   C only: it uses C++ keywords as names). */
#include "vorbis_modes.h"

#include "codec_internal.h"

int storm_vorbis_mode_flags(const vorbis_info *info, int *flags, int capacity)
{
    const codec_setup_info *codec = (const codec_setup_info *)info->codec_setup;
    if (!codec || codec->modes > capacity)
        return -1;
    for (int m = 0; m < codec->modes; ++m)
        flags[m] = codec->mode_param[m]->blockflag;
    return codec->modes;
}
