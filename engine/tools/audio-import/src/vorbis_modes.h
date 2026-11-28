#pragma once
#include <vorbis/codec.h>
#ifdef __cplusplus
extern "C"
#endif
    // Number of modes written to flags, or -1 when they do not fit or the encoder is not set up.
    int storm_vorbis_mode_flags(const vorbis_info *info, int *flags, int capacity);
