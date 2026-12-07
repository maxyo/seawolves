// The swash's chart (src/effects/swash_chart.cpp) copied texel for texel into its column of the ship wake's target
// (src/effects/ship_wake.cpp CopyChart), which the sea reads (sea_wakes.sh seaSwash).
#include "storm_common.sh"

SAMPLER2D(s_swashCopy, 0);
uniform vec4 u_swashCopy; // xy the column's corner in the target (gl_FragCoord, texels)

void main()
{
    gl_FragColor = texelFetch(s_swashCopy, ivec2(gl_FragCoord.xy - u_swashCopy.xy), 0);
}
