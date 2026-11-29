$input a_position
$output v_texcoord0
// The sea's surface height around the camera seen from above (src/effects/sea_height.cpp): at each point of a grid fixed
// over the square, the height of the water that stands there by the sea port's own surface code (sea_surface.sh, with
// the shore's waves) with the sea's registers of this frame. As Caribbean Legend's shore wetness finds it: the still
// point the choppy displacement carries onto the grid point, by four steps back along its error. The grid displaced
// forward instead folds where the breaking waves push their crests over the slower water behind: its triangles stood
// as teeth of water over the beach, and the wetness kept their shape.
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
    vec2 target = u_seaHeight.xy + a_position.xz * u_seaHeight.z;
    vec2 source = target;
    vec4 pos, coordinates, warp;
    vec3 normal;
    float foam;
    vec4 shore;
    for (int i = 0; i < 4; ++i)
    {
        shore = vec4(1.0, 1.0, 0.0, 0.0);
        seaSurface(source - u_vsc[7].xy, pos, normal, foam, coordinates, warp, shore);
        vec2 error = pos.xz - target;
        if (dot(error, error) < 0.0001)
            break;
        if (i < 3)
            source -= error * 0.75;
    }
    float height = pos.y - u_vsc[7].z;
    gl_Position = vec4(a_position.x, a_position.z * u_seaHeight.w, 0.5, 1.0);
    // Caribbean Legend's history takes the water's contact only where the place's shore field covers the column (its
    // band, which ends 1.5 m beyond the painted shoreline); elsewhere no water touches it and it dries. Under a town
    // the sea's waves run on undamped: taken, they wet every surface up to their crests.
    // y: the field's coverage, decided on per pixel (a vertex's no-water height interpolated would cut the edge in saw
    // teeth).
    v_texcoord0 = vec4(height, seaSurfBand(target - u_vsc[7].xy - u_vsc[11].xy).w, 0.0, 1.0);
}
