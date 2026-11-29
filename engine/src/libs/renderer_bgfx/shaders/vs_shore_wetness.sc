$input a_position
// The shore's wetness history (src/effects/shore_wetness.cpp): one triangle over the target; the fragment program
// finds its texel from gl_FragCoord.
#include "storm_common.sh"

void main()
{
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
}
