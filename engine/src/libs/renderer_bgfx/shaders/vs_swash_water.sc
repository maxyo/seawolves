$input a_position
$output v_texcoord0, v_texcoord1
// The sea's surface and surf around the camera seen from above for the swash (src/effects/swash_chart.cpp; drawn by
// src/effects/sea_height.cpp over the swash's square): at each point of a grid fixed over the square, the height of the
// water that stands there (sea_surface.sh seaStandingHeight) and the place's surf band there as the sea's pixel program
// takes it (seaBreakerInputs), with the sea's registers of this frame.
// a_position.xz: the grid point in units of the square's half side, about its centre.
#include "port_registers.sh"
#define PORT_VSC_COUNT PORT_VSC_SEA
#include "port_vs.sh"
#define SEA_SHORE
#include "sea_surface.sh"

// [0] xy the square's centre (the sea's drawn coordinates), z its half side, w the target's vertical flip.
uniform vec4 u_seaHeight;

void main()
{
    vec2 target = u_seaHeight.xy + a_position.xz * u_seaHeight.z;
    float height = seaStandingHeight(target);
    gl_Position = vec4(a_position.x, a_position.z * u_seaHeight.w, 0.5, 1.0);
    vec2 local = target - u_vsc[7].xy;
    vec4 band, wave;
    seaBreakerInputs(local, band, wave);
    // x the height, y the field's coverage (decided on per pixel, as vs_sea_height.sc), zw the shoreward direction;
    // x the breakers' phase without the clock's whole turns, y their lull.
    v_texcoord0 = vec4(height, seaSurfAt(local - u_vsc[11].xy).w, band.zw);
    v_texcoord1 = vec4(wave.xy, 0.0, 1.0);
}
