// The shares of a layered material's base and of its layers r, g, b by the mask's weights (Caribbean Legend's layer
// weights): the layers cover the sum of the weights (at most all), shared among them as b over g over r; the base
// takes the rest. The material programs (fs_ff_pbr.sc) and the ground's clip (fs_terrain_clip.sc) blend by them.
#ifndef FF_LAYERS_SH
#define FF_LAYERS_SH

vec4 ffLayerShares(vec3 weight)
{
    vec3 m = clamp(weight, 0.0, 1.0);
    float cover = min(m.r + m.g + m.b, 1.0);
    vec3 layered = vec3(m.r * (1.0 - m.g) * (1.0 - m.b), m.g * (1.0 - m.b), m.b);
    return vec4(1.0 - cover, layered * (cover / max(layered.r + layered.g + layered.b, 0.0001)));
}

vec4 ffLayerBlend(vec4 base, vec4 share, vec4 r, vec4 g, vec4 b)
{
    return base * share.x + r * share.y + g * share.z + b * share.w;
}
#endif
