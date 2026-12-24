// The painted ground's vertex numbers (render::PaintedVertex) as the painted programs take them: v_texcoord2 the weights and
// the upper road's fade, v_texcoord3 the slots' layers, v_texcoord4 the roads' coordinates, v_matDiffuse the lower
// road's fade and the roads' materials. The colours are read as they lie in the file, not as D3DCOLOR.
#ifndef FF_PAINTED_VERTEX_SH
#define FF_PAINTED_VERTEX_SH

vec4 ffPaintedLayers(vec2 slots)
{
    vec2 pair = floor(slots * 255.0 + 0.5);
    vec2 high = floor(pair / 16.0);
    vec2 low = pair - 16.0 * high;
    return vec4(low.x, high.x, low.y, high.y);
}

vec4 ffPaintedRoads(vec2 fadeAndRoads)
{
    float pair = floor(fadeAndRoads.y * 255.0 + 0.5);
    float lower = floor(pair / 16.0);
    return vec4(fadeAndRoads.x * 0.5, pair - 16.0 * lower, lower, 0.0);
}
#endif
