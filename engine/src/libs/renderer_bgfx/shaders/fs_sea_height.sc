$input v_texcoord0
// The sea's surface height above its still level (vs_sea_height.sc).
#include "storm_common.sh"

void main()
{
    gl_FragColor = vec4(v_texcoord0.x, 0.0, 0.0, 1.0);
}
