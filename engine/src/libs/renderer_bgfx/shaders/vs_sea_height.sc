$input a_position
$output v_texcoord0
// The sea's surface height around the camera seen from above (src/effects/sea_height.cpp): a grid of still-water
// points displaced by the sea port's own surface code (sea_surface.sh, with the shore's waves) with the sea's
// registers of this frame, laid flat into the height target; the higher surface wins the depth test where the
// choppy displacement folds the grid.
// a_position.xz: the grid point in units of the square's half side, about its centre.
#include "port_registers.sh"
#define PORT_VSC_COUNT PORT_VSC_SEA
#include "port_vs.sh"
#define SEA_SHORE
#include "sea_surface.sh"

// [0] xy the square's centre (the sea's drawn coordinates: world minus its vertex offset), z its half side, w the
// target's vertical flip (1 or -1, the backend's render target origin).
uniform vec4 u_seaHeight;

void main()
{
    vec2 drawn = u_seaHeight.xy + a_position.xz * u_seaHeight.z;
    vec4 pos, coordinates, warp;
    vec3 normal;
    float foam;
    vec4 shore = vec4(1.0, 1.0, 0.0, 0.0);
    seaSurface(drawn - u_vsc[7].xy, pos, normal, foam, coordinates, warp, shore);
    float height = pos.y - u_vsc[7].z;
    vec2 square = (pos.xz - u_seaHeight.xy) / u_seaHeight.z;
    // Depth 0.05 .. 0.95 (valid in both clip conventions): 4 mm of depth per metre, the higher nearer.
    gl_Position = vec4(square.x, square.y * u_seaHeight.w, clamp(0.5 - 0.004 * height, 0.05, 0.95), 1.0);
    // Caribbean Legend's history takes the water's contact only where the place's shore field covers the column (its
    // band, which ends 1.5 m beyond the painted shoreline); elsewhere no water touches it and it dries. Under a town
    // the sea's waves run on undamped: taken, they wet every surface up to their crests.
    // y: the field's coverage, decided on per pixel (a vertex's no-water height interpolated would cut the edge in saw
    // teeth).
    v_texcoord0 = vec4(height, seaSurfBand(pos.xz - u_vsc[7].xy - u_vsc[11].xy).w, 0.0, 1.0);
}
