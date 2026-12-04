$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog
// The velocity copy of a moving draw with vs_ff, vs_ff_unlit and their skinned twins (effects/temporal.hpp): its
// motion vector where it is the scene's nearest surface (depth test equal).
#include "storm_common.sh"
#include "fx_velocity.sh"

void main()
{
    gl_FragColor = fxVelocity(gl_FragCoord.xy, gl_FragCoord.z);
}
