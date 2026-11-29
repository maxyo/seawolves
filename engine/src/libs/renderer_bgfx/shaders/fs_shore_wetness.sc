// The shore's wetness history (src/effects/shore_wetness.cpp), Caribbean Legend's fft shore wetness: at each texel
// of the sea height's square and each of sixteen heights above the still level (four layers of four channels), the
// contact of the displaced water with that height, soft over the edge, raises the wetness at the game's speed; without
// contact it dries over the game's drying time. One pass per quantity: the darkening's layers or the film's.
#include "storm_common.sh"

SAMPLER2DARRAY(s_shorePrevious, 0); // the history the last update wrote (u_shoreWet[1].z 1)
SAMPLER2D(s_seaHeight, 1);          // the surface's height above the still level (far below where no water reaches)
// [0] xy the square written (world x, z of its smallest corner), z its side (metres), w its texels along a side
// [1] xy the previous history's square, z 1 = there is one, w the quantity's first layer
// [2] x the edge, y the rise this step (1 - exp(-speed dt)), z the quantity's drying this step (dt / drying)
// [3] x the height step between the channels
uniform vec4 u_shoreWet[4];

vec4 shoreWetLayer(float water, vec2 before, bool held, float layer)
{
    vec4 wet = held ? texture2DArrayLod(s_shorePrevious, vec3(before, u_shoreWet[1].w + layer), 0.0) : vec4_splat(0.0);
    vec4 heights = (vec4(0.0, 1.0, 2.0, 3.0) + 4.0 * layer) * u_shoreWet[3].x;
    float edge = u_shoreWet[2].x;
    // Every column takes the contact of the water there, as theirs does over its shore field: under the land within it
    // the sea's surface lies at its still level, so the sand just above the waterline stays in the still water's
    // contact; beyond it (vs_sea_height.sc) the surface lies far below and every height dries.
    vec4 contact = smoothstep(-edge, edge, water - heights);
    return clamp(wet + contact * u_shoreWet[2].y * (1.0 - wet) - (1.0 - contact) * u_shoreWet[2].z, 0.0, 1.0);
}

void main()
{
    vec2 uv = gl_FragCoord.xy / u_shoreWet[0].w;
    vec2 world = u_shoreWet[0].xy + uv * u_shoreWet[0].z;
    vec2 before = (world - u_shoreWet[1].xy) / u_shoreWet[0].z;
    bool held = u_shoreWet[1].z > 0.5 && all(greaterThanEqual(before, vec2_splat(0.0))) &&
                all(lessThan(before, vec2_splat(1.0)));
    float water = texture2DLod(s_seaHeight, uv, 0.0).r;
    gl_FragData[0] = shoreWetLayer(water, before, held, 0.0);
    gl_FragData[1] = shoreWetLayer(water, before, held, 1.0);
    gl_FragData[2] = shoreWetLayer(water, before, held, 2.0);
    gl_FragData[3] = shoreWetLayer(water, before, held, 3.0);
}
