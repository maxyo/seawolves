// The shore's wetness history (src/effects/shore_wetness.cpp), Caribbean Legend's fft shore wetness: at each texel
// of the sea height's square and each of four heights above the still level (one per channel), the contact of the
// displaced water with that height, soft over the edge, raises the wetness at the game's speed; without contact it
// dries over the game's drying time. Layer 0 the darkening's wetness, layer 1 the film's.
#include "storm_common.sh"

SAMPLER2DARRAY(s_shorePrevious, 0); // the history the last update wrote (u_shoreWet[1].z 1)
SAMPLER2D(s_seaHeight, 1);          // the surface's height above the still level, 0 where no water reaches
// [0] xy the square written (world x, z of its smallest corner), z its side (metres), w its texels along a side
// [1] xy the previous history's square, z 1 = there is one
// [2] x the edge, y the rise this frame (1 - exp(-speed dt)), z the darkening's drying this frame (dt / drying),
//     w the film's
// [3] x the height step between the channels
uniform vec4 u_shoreWet[4];

void main()
{
    vec2 texel = gl_FragCoord.xy;
    vec2 uv = texel / u_shoreWet[0].w;
    vec2 world = u_shoreWet[0].xy + uv * u_shoreWet[0].z;
    vec4 wet = vec4_splat(0.0);
    vec4 film = vec4_splat(0.0);
    vec2 before = (world - u_shoreWet[1].xy) / u_shoreWet[0].z;
    if (u_shoreWet[1].z > 0.5 && all(greaterThanEqual(before, vec2_splat(0.0))) && all(lessThan(before, vec2_splat(1.0))))
    {
        wet = texture2DArrayLod(s_shorePrevious, vec3(before, 0.0), 0.0);
        film = texture2DArrayLod(s_shorePrevious, vec3(before, 1.0), 0.0);
    }
    float water = texture2DLod(s_seaHeight, uv, 0.0).r;
    vec4 heights = vec4(0.0, 1.0, 2.0, 3.0) * u_shoreWet[3].x;
    float edge = u_shoreWet[2].x;
    vec4 contact = water != 0.0 ? smoothstep(-edge, edge, water - heights) : vec4_splat(0.0);
    wet = clamp(wet + contact * u_shoreWet[2].y * (1.0 - wet) - (1.0 - contact) * u_shoreWet[2].z, 0.0, 1.0);
    film = clamp(film + contact * u_shoreWet[2].y * (1.0 - film) - (1.0 - contact) * u_shoreWet[2].w, 0.0, 1.0);
    gl_FragData[0] = wet;
    gl_FragData[1] = film;
}
