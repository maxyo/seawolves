// The shares of a layered material's base and of its layers r, g, b by its mask's weights: the layers cover the sum
// of the weights (at most all), shared among them as b over g over r; the base takes the rest. The material programs
// (fs_ff_pbr.sc) and the ground's clip (fs_terrain_clip.sc) blend by them.
#ifndef FF_LAYERS_SH
#define FF_LAYERS_SH

vec4 ffLayerShares(vec3 weight)
{
    vec3 w = clamp(weight, 0.0, 1.0);
    // Laid front to back like paint: b on top, g under what b leaves, r under both.
    float topShare = w.b;
    float middleShare = w.g * (1.0 - topShare);
    float bottomShare = w.r * (1.0 - w.g) * (1.0 - topShare);
    // Scaled so that together they cover the weights' sum, at most everything.
    float covered = min(w.r + w.g + w.b, 1.0);
    float scale = covered / max(topShare + middleShare + bottomShare, 0.0001);
    return vec4(1.0 - covered, vec3(bottomShare, middleShare, topShare) * scale);
}

vec4 ffLayerBlend(vec4 base, vec4 share, vec4 r, vec4 g, vec4 b)
{
    return base * share.x + r * share.y + g * share.z + b * share.w;
}
#endif
