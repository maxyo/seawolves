// The wind's bend of plants and tents (renderer_bgfx README, "Wind"). Included by ff_vertex.sh in the lit programs.
// Caribbean Legend's technique with its numbers (GPU Gems 3, ch. 16): a plant's vertex colour R or G marks a palm's
// or a tree's moving part and B a shrub's, the second texture coordinates' v how far up its leaf the vertex is; a
// tent's R marks the cloth that sags and waves, B its hanging edge. A game without marks bends a plant by its height
// above the object's lowest point. The wind's direction, strength and gusts are the weather's (environment::State).
// u_fxSway[0]: xyz the wind's direction in view space, w the kind: 0 none, 1 plant, 2 tent, 3 by height, 4 foliage
// u_fxSway[1]: x seconds (wrapped at effects::kSwaySeconds), y the wind's strength 0..1, z the gusts' gain (1 none),
//              w foliage: the clock's speed
// u_fxSway[2]: x by height: the object's lowest y, y 1 / its extent, z how far its top sways at full wind (metres);
//              foliage: xy the wind's direction in the world's xz, z the wind's gain, w the boughs' gain
// u_fxSway[3]: foliage: x the leaves' flutter gain, y the distance where the motion's detail ends, z 1: all motion
//              fades out there, w the trunk's gain
uniform vec4 u_fxSway[4];

// A palm's or a tree's sway along the wind, in units of its amplitude: a slow swing, faster and leaning in a strong
// wind, larger in a gust. phase: where the plant stands (neighbours swing apart).
float ffSwing(float t, float phase, float strength, float gust)
{
    float strong = smoothstep(0.55, 1.0, strength);
    float wave = 0.5 + 0.5 * sin(t * 0.18 + phase * 2.37);
    float gusting = pow(wave, 8.0) * mix(0.65, 1.0, 0.5 + 0.5 * sin(t * 0.07 + phase * 0.61));
    float swing = mix(sin(t + phase), sin(t * 1.5 + phase), strong);
    return strong * 3.04 + swing * mix(1.0, 0.45, strong) * (1.0 + 0.65 * gusting * gust) * mix(1.0, 3.0, strong);
}

// The vertex's shift: model space along its normal (returned in `normalShift`), view space along the wind (the
// result). P, N: the vertex's model position and normal; color: its colour; uv1: its second texture coordinates;
// scale: the model's scale.
vec3 ffSway(vec3 P, vec3 N, vec4 color, vec2 uv1, float scale, out float normalShift)
{
    normalShift = 0.0;
    float kind = u_fxSway[0].w;
    if (kind < 0.5)
        return vec3_splat(0.0);
    float t = u_fxSway[1].x;
    float strength = u_fxSway[1].y;
    float gust = u_fxSway[1].z;
    float phase = dot(P.xz, vec2(0.11, 0.07));
    float along = 0.0;
    if (kind < 1.5)
    {
        float leaf = clamp(abs(uv1.y), 0.0, 1.0);
        float bend = leaf * leaf;
        float palm = clamp(max(color.r, color.g), 0.0, 1.0);
        float shrub = clamp(color.b, 0.0, 1.0);
        float amplitude = 0.25 * mix(0.5, 1.0, strength) * gust * scale;
        along = ffSwing(t, phase, strength, gust) * amplitude * bend * palm;
        // The leaves flutter along their normals, more in a strong wind.
        normalShift = sin(t * 1.5 + leaf * 12.566 + uv1.x * 3.1416 + phase * 1.37) * 0.05 * amplitude *
                      mix(1.0, 2.0, smoothstep(0.55, 1.0, strength)) * smoothstep(0.0, 1.0, leaf) * bend * palm;
        // A shrub shivers.
        along += (sin(t * 1.12 + phase) * 0.045 * gust + (gust - 1.0) * 0.16) * mix(0.5, 1.5, strength) * bend * shrub;
    }
    else if (kind < 2.5)
    {
        float cloth = smoothstep(0.25, 0.75, color.r);
        float edge = clamp(color.b, 0.0, 1.0);
        float wind = strength * gust;
        normalShift = (sin(t * 2.0 + uv1.x * 6.0) * 0.03 * mix(1.0, 2.5, edge) + sin(t * 6.0 + uv1.x * 20.0) * 0.01 * edge) *
                      wind * cloth;
    }
    else if (kind < 3.5)
    {
        float w = clamp((P.y - u_fxSway[2].x) * u_fxSway[2].y, 0.0, 1.0);
        along = (ffSwing(t, phase, strength, gust) * mix(0.5, 1.0, strength) * gust + 0.1 * sin(t * 3.0 + phase * 5.0)) *
                u_fxSway[2].z * w * w;
    }
    return u_fxSway[0].xyz * along;
}

#ifdef FF_FOLIAGE_MESH
// `v` turned by `angle` about the unit `axis` (Rodrigues' rotation formula, written with the double cross product).
vec3 ffTurnAbout(vec3 v, vec3 axis, float angle)
{
    vec3 across = cross(axis, v);
    return v + sin(angle) * across + (1.0 - cos(angle)) * cross(axis, across);
}

// One wave running through a tree: its height over a point `p` of the tree's frame, and the slope of it. xyz the
// wave's direction over its length in radians a metre, w its speed in radians a second.
float ffTreeWave(vec3 p, vec4 wave, float t, float phase, out vec3 slope)
{
    float x = dot(p, wave.xyz) - wave.w * t + phase;
    slope = cos(x) * wave.xyz;
    return sin(x);
}

// An instanced tree's vertex moved by the wind in the tree's own frame (the rows of the instance's transform,
// ff_instances.sh). The whole tree leans along the wind by its height squared, the lean swelling with slow gusts;
// two slow waves (along and across the wind) sway its boughs and a short fast one ripples its leaves; leaf cards
// (anchor.w 4) and fronds (3, 4.75) flutter about their anchors (anchor.xyz). What grows on a wall or in a pot
// indoors (3.75) stands still. Trees apart swing apart, and the detail
// fades out with the distance. `n` follows the move: (I + J)^-T n to first order, J the move's derivative.
vec3 ffFoliageSway(vec3 p, inout vec3 n, vec4 anchor, vec4 row0, vec4 row1, vec4 row2)
{
    float breeze = clamp(u_fxSway[1].y, 0.0, 1.0) * u_fxSway[2].z;
    float shiver = clamp(u_fxSway[1].y * u_fxSway[1].z, 0.0, 1.0) * u_fxSway[2].z;
    if (u_fxSway[0].w < 3.5 || max(breeze, shiver) <= 0.0 || p.y <= 0.0 || abs(anchor.w - 3.75) < 0.125)
        return p;
    // The wind in the tree's frame: its axes carry the instance's scale, so a world vector divides by their squares.
    vec2 windXz = u_fxSway[2].xy;
    vec3 squares = row0.xyz * row0.xyz + row1.xyz * row1.xyz + row2.xyz * row2.xyz;
    vec3 local = (row0.xyz * windXz.x + row2.xyz * windXz.y) / squares;
    if (dot(local, local) < 1e-8)
        return p;
    vec3 downwind = normalize(local);
    vec3 crosswind = vec3(downwind.z, 0.0, -downwind.x);

    float t = u_fxSway[1].x * u_fxSway[1].w;
    float phase = dot(vec2(row0.w, row2.w), vec2(0.173, 0.097));
    float reach = max(u_fxSway[3].y, 1.0);
    float far = length(mul(u_model[0], vec4(row0.w, row1.w, row2.w, 1.0)).xyz);
    if (u_fxSway[3].z > 0.5)
    {
        float shown = 1.0 - smoothstep(0.75 * reach, reach, far);
        breeze *= shown;
        shiver *= shown;
        if (max(breeze, shiver) <= 0.0)
            return p;
    }
    float close = 1.0 - smoothstep(0.5 * reach, reach, far);

    // A leaf card turns about a tilted axis of its own by two beating waves; the radius keeps the turn to the card
    // (the game's fronds reach about 4 m from their anchor, its leaves 2 m).
    vec3 arm = p - anchor.xyz;
    float armLength = length(arm);
    bool frond = anchor.w < 3.5 || anchor.w > 4.5;
    if (anchor.w > 2.5 && anchor.w < 5.5 && close > 0.0 && armLength > 1e-5 && armLength < (frond ? 4.0 : 2.0))
    {
        float seed = phase + dot(anchor.xyz, vec3(2.03, 1.41, 0.67));
        vec3 axis = normalize(vec3(cos(seed), 0.45, sin(seed)));
        float beat = 0.6 * sin(6.3 * t + seed) + 0.4 * sin(10.9 * t + 1.7 * seed);
        float angle = beat * (frond ? 0.04 : 0.10) * shiver * u_fxSway[3].x * close;
        p = anchor.xyz + ffTurnAbout(arm, axis, angle);
        n = ffTurnAbout(n, axis, angle);
    }

    float height = max(u_fxInstanceBand[1].x, 0.01);
    float up = clamp(p.y / height, 0.0, 1.0);
    float weight = up * up;
    vec3 weightSlope = vec3(0.0, p.y < height ? 2.0 * up / height : 0.0, 0.0);
    float gust = 0.6 + 0.22 * sin(0.71 * t + phase) + 0.18 * sin(1.29 * t + 1.9 * phase);
    float bough = min(height, 20.0) * close;
    vec3 slopeA;
    vec3 slopeB;
    vec3 slopeC;
    float waveA = ffTreeWave(p, vec4(0.27, 0.21, 0.17, 1.6), t, phase, slopeA);
    float waveB = ffTreeWave(p, vec4(-0.22, 0.33, 0.29, 2.1), t, 1.4 * phase, slopeB);
    float waveC = ffTreeWave(p, vec4(1.9, 2.4, -1.6, 7.3), t, 2.3 * phase, slopeC);
    // Metres down the wind and across it, before the height's weight.
    float boughs = u_fxSway[2].w;
    float down = 0.032 * height * gust * u_fxSway[3].w + (0.008 * bough * waveA + 0.016 * close * waveC) * boughs;
    float side = 0.0055 * bough * waveB * boughs;
    vec3 downSlope = (0.008 * bough * slopeA + 0.016 * close * slopeC) * boughs;
    vec3 sideSlope = 0.0055 * bough * boughs * slopeB;
    vec3 gradDown = (weightSlope * down + weight * downSlope) * breeze;
    vec3 gradSide = (weightSlope * side + weight * sideSlope) * breeze;
    n = normalize(n - gradDown * dot(downwind, n) - gradSide * dot(crosswind, n)) * length(n);
    return p + (downwind * down + crosswind * side) * (weight * breeze);
}
#endif
