$input a_position, a_normal, a_texcoord0
$output v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_foam, v_position, v_normal
// The sea's vertex program (technique Sea2 of src/techniques/weather/sea.fx): the wave field's surface
// (sea_surface.sh); the pixel program shades it from the field's slopes per pixel (fs_port_sea2.sc).
// Registers (src/libs/sea/src/sea.cpp): c0 x the fog's exp2 factor per clip-space depth, yz the whitecaps' fade from
// and to (metres from the camera);
// c4..c10 the surface, c11..c17 the shore (sea_surface_gpu.hpp); c18..c21 world * view * projection; c22 the camera.
#include "port_registers.sh"
#define PORT_VSC_COUNT PORT_VSC_SEA
#include "port_vs.sh"
#define SEA_SHORE
#include "sea_surface.sh"
#include "sea_wakes.sh"

void main()
{
    // The point of the still water the vertex is displaced from (metres from the mesh's origin): the flat grid's,
    // or the CPU's in the texture coordinates.
    vec2 still = u_vsc[8].w != 0.0 ? a_position.xz : a_texcoord0.xy;
    vec4 pos, normal, coordinates, warp;
    float foam;
    vec4 shore = vec4(1.0, 1.0, 0.0, 0.0);
    seaVertex(a_position, a_normal, still, pos, normal, foam, coordinates, warp, shore);
    // A game's FFT ship wake raises its waves (the pixel shader takes their slope).
    pos.y += seaShipWake(pos.xz).w;
    vec4 clip = vec4(dot(pos, u_vsc[18]), dot(pos, u_vsc[19]), dot(pos, u_vsc[20]), dot(pos, u_vsc[21]));

    // The shore's share of the FFT slopes and the calm strips' weight (sea_surface.sh seaSurfDisplace).
    v_texcoord0 = vec4(still, shore.xy);
    v_texcoord1 = vec4(u_vsc[22].xyz - pos.xyz, shore.z); // towards the eye; the breaking waves' slope
    v_texcoord2 = coordinates;                         // the main cascade's sample coordinates (sea_surface.sh)
    v_texcoord3 = warp;                                // and the warp's derivatives
    // The water's depth over the sea floor and its map's coverage (the water's colour); the sea's own position, for
    // the wakes (sea_wakes.sh).
    v_texcoord4 = vec4(seaFloorDepth(pos.xz - u_vsc[7].xy, pos.y), pos.xz);
    // The surf's foam (sea_surface.sh seaBreakerInputs) at the still point.
    vec4 foamBand, foamWave;
    seaBreakerInputs(still, foamBand, foamWave);
    v_position = foamBand;
    v_normal = foamWave;
    // The fog: the scene's height fog as the land takes it (the effects' aerial fog: the distance and the height above
    // the eye, as the fixed-function vertex lays them out), or the exponent (base 2) of the game's own sea fog factor
    // (v_foam.x: linear in the depth, so it interpolates exactly; fs_port_sea2.sc seaFogged).
    v_fog = vec4(length(v_texcoord1.xyz), 1.0, clip.w, pos.y - u_vsc[22].y);
    // The whitecaps' foam on the water here and their fade with the distance (1 near .. 0 far).
    float fade = u_vsc[0].z > u_vsc[0].y ? 1.0 - smoothstep(u_vsc[0].y, u_vsc[0].z, length(v_texcoord1.xyz)) : 0.0;
    v_foam = vec4(clip.z * u_vsc[0].x, shore.w, foam, fade);
    gl_Position = mul(u_ffProj, clip);
}
