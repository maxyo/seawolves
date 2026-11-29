// The wind's bend of plants and tents (renderer_bgfx README, "Wind"). Included by ff_vertex.sh in the lit programs.
// Caribbean Legend's technique with its numbers (GPU Gems 3, ch. 16): a plant's vertex colour R or G marks a palm's
// or a tree's moving part and B a shrub's, the second texture coordinates' v how far up its leaf the vertex is; a
// tent's R marks the cloth that sags and waves, B its hanging edge. A game without marks bends a plant by its height
// above the object's lowest point. The wind's direction, strength and gusts are the weather's (environment::State).
// u_fxSway[0]: xyz the wind's direction in view space, w the kind: 0 none, 1 plant, 2 tent, 3 by height, 4 foliage
// u_fxSway[1]: x seconds (wrapped at effects::kSwaySeconds), y the wind's strength 0..1, z the gusts' gain (1 none),
//              w foliage: the clock's speed
// u_fxSway[2]: x by height: the object's lowest y, y 1 / its extent, z how far its top sways at full wind (metres);
//              foliage: xy the wind's direction in the world's xz, z the wind's gain, w the bend's gain
// u_fxSway[3]: foliage: x the leaves' flutter gain, y the distance where the motion's detail ends, z 1: all motion
//              fades out there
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
vec3 ffRotate(vec3 v, vec3 axis, float angle)
{
    float s = sin(angle);
    float c = cos(angle);
    return v * c + cross(axis, v) * s + axis * dot(axis, v) * (1.0 - c);
}

// An instanced tree's vertex moved by the wind in the tree's own frame (Caribbean Legend's foliage motion, its numbers):
// a leaf card (anchor.w 3 a frond, 4 a leaf) turns about its anchor (anchor.xyz); the whole tree bends along the wind
// by its height squared, with gusts, and two branch waves and a ripple run through it. The detail fades out with
// distance. `n` turns with the vertex. footScale, axes: the instance's records (ff_instances.sh).
vec3 ffFoliageSway(vec3 p, inout vec3 n, vec4 anchor, vec4 footScale, vec4 axes)
{
    float wind = clamp(u_fxSway[1].y, 0.0, 1.0) * u_fxSway[2].z;
    float flutter = clamp(u_fxSway[1].y * u_fxSway[1].z, 0.0, 1.0) * u_fxSway[2].z;
    if (u_fxSway[0].w < 3.5 || max(wind, flutter) <= 0.0 || p.y <= 0.0)
        return p;
    vec3 axisX = vec3(axes.x, 0.0, axes.y);
    vec3 axisZ = vec3(axes.z, 0.0, axes.w);
    vec3 windWorld = vec3(u_fxSway[2].x, 0.0, u_fxSway[2].y);
    vec3 along = vec3(dot(windWorld, axisX) / dot(axisX, axisX), 0.0, dot(windWorld, axisZ) / dot(axisZ, axisZ));
    if (dot(along, along) < 1e-8)
        return p;
    along = normalize(along);
    vec3 across = cross(vec3(0.0, 1.0, 0.0), along);
    float t = u_fxSway[1].x * u_fxSway[1].w;
    float phase = dot(footScale.xz, vec2(0.11, 0.07));
    float reach = max(u_fxSway[3].y, 1.0);
    float distance = length(mul(u_model[0], vec4(footScale.xyz, 1.0)).xyz);
    if (u_fxSway[3].z > 0.5)
    {
        float fade = 1.0 - smoothstep(reach * 0.75, reach, distance);
        wind *= fade;
        flutter *= fade;
        if (max(wind, flutter) <= 0.0)
            return p;
    }
    float detail = 1.0 - smoothstep(reach * 0.5, reach, distance);

    vec3 offset = p - anchor.xyz;
    float radius = length(offset);
    bool frond = anchor.w < 3.5;
    if (anchor.w > 2.5 && anchor.w < 5.5 && radius > 1e-5 && radius < (frond ? 4.0 : 2.0) && detail > 0.0)
    {
        float leafPhase = phase + dot(anchor.xyz, vec3(1.37, 2.11, 0.73));
        vec3 axis = normalize(vec3(sin(leafPhase), 0.35, cos(leafPhase)));
        float wave = 0.55 * sin(t * 7.2 + leafPhase) + 0.45 * sin(t * 11.8 + leafPhase * 1.31);
        float angle = wave * (frond ? 0.035 : 0.12) * flutter * u_fxSway[3].x * detail;
        p = anchor.xyz + ffRotate(offset, axis, angle);
        n = ffRotate(n, axis, angle);
    }

    float height = max(u_fxInstanceBand[1].x, 0.01);
    float h = clamp(p.y / height, 0.0, 1.0);
    float mask = h * h;
    vec3 slope = vec3(0.0, (p.y > 0.0 && p.y < height) ? 2.0 * h / height : 0.0, 0.0);
    float gust = 0.55 + 0.25 * sin(t * 0.63 + phase) + 0.2 * sin(t * 1.17 + phase * 1.73);
    float bend = height * 0.035 * gust;
    wind *= u_fxSway[2].w;
    vec3 wave1 = vec3(0.31, 0.19, 0.23);
    vec3 wave2 = vec3(-0.27, 0.29, 0.37);
    vec3 wave3 = vec3(2.3, 1.7, -1.9);
    float a = dot(p, wave1) + t * 1.43 + phase;
    float b = dot(p, wave2) - t * 1.91 + phase * 1.31;
    float c = dot(p, wave3) + t * 6.7 + phase * 2.17;
    float capped = min(height, 20.0);
    float branch = capped * 0.009 * detail;
    float ripple = 0.018 * detail;
    float sway = capped * 0.006 * detail;
    float u = bend + branch * sin(a) + ripple * sin(c);
    float v = sway * sin(b);
    // The normal follows the bend: the displacement's derivatives make the moved frame (its columns' cross products).
    vec3 du = (slope * u + mask * (branch * cos(a) * wave1 + ripple * cos(c) * wave3)) * wind;
    vec3 dv = (slope * v + mask * (sway * cos(b) * wave2)) * wind;
    vec3 jx = vec3(1.0, 0.0, 0.0) + along * du.x + across * dv.x;
    vec3 jy = vec3(0.0, 1.0, 0.0) + along * du.y + across * dv.y;
    vec3 jz = vec3(0.0, 0.0, 1.0) + along * du.z + across * dv.z;
    n = normalize(cross(jy, jz) * n.x + cross(jz, jx) * n.y + cross(jx, jy) * n.z) * length(n);
    return p + (along * u + across * v) * (mask * wind);
}
#endif
