// The light a scene picture (8 bits a channel, gamma 2) holds for a game's camera: scales that bring a colour into
// 0..1 and back by its brightest channel `peak`, so all three keep their ratio up to the brightest light the camera's
// table takes. By the luminance a warm light past 1.8 lost its red to the clip, then its green, and turned yellow.
// Plain arithmetic: the CPU check compiles this file too.
#ifndef FX_CAMERA_RANGE_SH
#define FX_CAMERA_RANGE_SH

#define FX_CAMERA_WHITE 16.0 // 2 to the kAcesLutLog2Max (color_lut.hpp), the light held as 1
#define FX_CAMERA_SHOULDER (1.0 - 1.0 / FX_CAMERA_WHITE)

float fxCameraCompress(float peak)
{
    return 1.0 / (1.0 + FX_CAMERA_SHOULDER * peak);
}

float fxCameraExpand(float peak)
{
    return 1.0 / (1.0 - FX_CAMERA_SHOULDER * min(peak, 1.0));
}
#endif
