$input a_position, a_normal, a_texcoord0, a_texcoord1
$output v_texcoord0, v_normal, v_position
// The ground's clip (src/effects/terrain_clip.hpp): a ground draw seen from above. Its model matrix is its world one in
// the clip's volume space (origin at the clip's centre and base height) times the clip's projection, which
// u_fxClipToVolume undoes for the position and the normal's direction.
#include "storm_common.sh"

uniform mat4 u_fxClipToVolume;

void main()
{
    gl_Position = mul(u_modelViewProj, vec4(a_position.xyz, 1.0));
    v_texcoord0 = vec4(a_texcoord0.xy, a_texcoord1.xy);
    v_normal = vec4(mul(u_fxClipToVolume, vec4(mul(u_model[0], vec4(a_normal, 0.0)).xyz, 0.0)).xyz, 0.0);
    v_position = vec4(mul(u_fxClipToVolume, mul(u_model[0], vec4(a_position.xyz, 1.0))).xyz, 1.0);
}
