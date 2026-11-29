$input v_texcoord0
// The sea's surface height above its still level (vs_sea_height.sc); where the place's shore field does not cover the
// column, a height below every height of the shore's wetness history by more than its edge: no water reaches it.
#include "storm_common.sh"

#define SEA_HEIGHT_NO_WATER -64.0

void main()
{
    gl_FragColor = vec4(v_texcoord0.y > 0.0001 ? v_texcoord0.x : SEA_HEIGHT_NO_WATER, 0.0, 0.0, 1.0);
}
