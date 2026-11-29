$input a_position, a_normal, a_texcoord0
$output v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_foam
// The sea's vertex program (technique Sea2 of src/techniques/weather/sea.fx): the wave field's surface
// (sea_surface.sh); the pixel program shades it from the field's slopes per pixel (fs_port_sea2.sc).
// Registers (src/libs/sea/src/sea.cpp): c0 x the fog's exp2 factor per clip-space depth, yz the whitecaps' fade from
// and to (metres from the camera);
// c4..c10 the surface (sea_surface_gpu.hpp); c11..c14 world * view * projection; c15 the camera.
#include "port_registers.sh"
#define PORT_VSC_COUNT PORT_VSC_SEA
#include "port_vs.sh"
#include "sea_surface.sh"

void main()
{
    // The point of the still water the vertex is displaced from (metres from the mesh's origin): the flat grid's,
    // or the CPU's in the texture coordinates.
    vec2 still = u_vsc[8].w != 0.0 ? a_position.xz : a_texcoord0.xy;
    vec4 pos, normal, coordinates, warp;
    float foam;
    seaVertex(a_position, a_normal, still, pos, normal, foam, coordinates, warp);
    vec4 clip = vec4(dot(pos, u_vsc[11]), dot(pos, u_vsc[12]), dot(pos, u_vsc[13]), dot(pos, u_vsc[14]));

    v_texcoord0 = vec4(still, 0.0, 0.0);
    v_texcoord1 = vec4(u_vsc[15].xyz - pos.xyz, 0.0); // towards the eye
    v_texcoord2 = coordinates;                         // the main cascade's sample coordinates (sea_surface.sh)
    v_texcoord3 = warp;                                // and the warp's derivatives
    v_texcoord4 = vec4(0.0, 0.0, pos.xz);              // the sea's own position, for the wakes (sea_wakes.sh)
    // The fog: the scene's height fog as the land takes it (the effects' aerial fog: the distance and the height above
    // the eye, as the fixed-function vertex lays them out), or the game's own sea fog factor (v_foam.x).
    v_fog = vec4(length(v_texcoord1.xyz), 1.0, clip.w, pos.y - u_vsc[15].y);
    // The whitecaps' foam on the water here and their fade with the distance (1 near .. 0 far).
    float fade = u_vsc[0].z > u_vsc[0].y ? 1.0 - smoothstep(u_vsc[0].y, u_vsc[0].z, length(v_texcoord1.xyz)) : 0.0;
    v_foam = vec4(exp2(clip.z * u_vsc[0].x), 0.0, foam, fade);
    gl_Position = mul(u_ffProj, clip);
}
