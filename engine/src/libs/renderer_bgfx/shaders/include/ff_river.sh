// Running water on a strip of geometry: a river, a fall or a pond (renderer_bgfx README, "Rivers"). Included by
// fs_ff_pbr.sc for the RIVER block. The strip's first coordinates: u across it 0..1, v along it downstream (over a pond
// both are the plan's). Its vertex colour: r the foam, g half the ripples' strength, b the opacity. Its second
// coordinates, constant along a strip: x the kind and y the speed (see ffRiverStrip).

struct RiverStrip
{
    float pond;   // 1 = still water: ripples only
    float speed;  // the flow's, in the game's units; negative upstream
    float impact; // 0..1: under the foot of a fall
    vec3 tint;    // the water's own colour (linear)
    float tinted; // 1 = it has one
};

// The two numbers of a strip: x = -(4100 + kind) with y the speed, or, with a colour of its own, x = -(8192 + kind + 4 *
// (10000 + 1000 * speed)) with y the colour 0xRRGGBB. Kinds: 1 river, 2 fall, 3 pond. A fraction of x up to 3/8
// further down is the impact. Rounded: an interpolated constant is not exact.
RiverStrip ffRiverStrip(vec2 control)
{
    RiverStrip s;
    float number = -control.x;
    float code = floor(number + 0.5);
    s.impact = clamp((number - code) / 0.375, 0.0, 1.0);
    s.tinted = step(8193.0, code);
    s.tint = vec3_splat(0.0);
    float kind = code - 4100.0;
    s.speed = control.y;
    if (s.tinted > 0.5)
    {
        float rest = floor((code - 8192.0) / 4.0);
        kind = code - 8192.0 - 4.0 * rest;
        s.speed = (rest - 10000.0) * 0.001;
        float rgb = floor(control.y + 0.5);
        float r = floor(rgb / 65536.0);
        float g = floor((rgb - r * 65536.0) / 256.0);
        s.tint = fxSrgbDecode(clamp(vec3(r, g, rgb - r * 65536.0 - g * 256.0) / 255.0, 0.0, 1.0));
    }
    s.pond = step(2.5, kind);
    return s;
}

// What a plain strip has in place of its vertices' colour: the foam, half the ripples' strength, the opacity.
#define FF_RIVER_PLAIN vec3(0.25, 0.6, 0.85)

// The pattern repeats after this many cells along the flow, so it can scroll by a wrapped offset without a jump.
#define FF_RIVER_CELLS 64.0

float ffRiverHash(vec2 cell)
{
    cell.y -= FF_RIVER_CELLS * floor(cell.y / FF_RIVER_CELLS);
    vec3 q = fract(cell.xyx * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// Smooth noise at p, 0..1 (x), and its slope over p (yz).
vec3 ffRiverNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 w = f * f * (3.0 - 2.0 * f);
    vec2 dw = 6.0 * f * (1.0 - f);
    float a = ffRiverHash(i);
    float b = ffRiverHash(i + vec2(1.0, 0.0));
    float c = ffRiverHash(i + vec2(0.0, 1.0));
    float d = ffRiverHash(i + vec2(1.0, 1.0));
    float e = a - b - c + d;
    return vec3(a + (b - a) * w.x + (c - a) * w.y + e * w.x * w.y, dw * (vec2(b - a, c - a) + e * w.yx));
}

// The noise over cells `cells` to a unit of uv, carried downstream `run` units a second, and faded to its mean where
// its cells are smaller than the pixels (`pixel`: uv a pixel).
vec3 ffRiverWaves(vec2 uv, vec2 cells, float run, float time, vec2 pixel)
{
    float offset = FF_RIVER_CELLS * fract(time * run * cells.y / FF_RIVER_CELLS);
    vec3 n = ffRiverNoise(vec2(uv.x * cells.x, uv.y * cells.y - offset));
    vec2 size = pixel * cells;
    float seen = 1.0 - smoothstep(0.35, 1.0, max(size.x, size.y));
    return vec3(0.5 + (n.x - 0.5) * seen, n.yz * seen);
}

struct RiverLook
{
    vec2 slope;  // the surface's, along u and v
    float fall;  // 0 level water .. 1 a fall
    float foam;  // 0..1
    float cover; // the strip's share of the pixel: a fall breaks into streams
};

// level: the up component of the strip's own normal.
RiverLook ffRiverLook(RiverStrip s, vec2 uv, vec2 pixel, vec3 paint, float level, float time)
{
    RiverLook look;
    float run = 0.65 * s.speed;
    float steep = (1.0 - s.pond) * sqrt(max(1.0 - level * level, 0.0));
    look.fall = smoothstep(0.2, 0.8, steep);
    // The ripples: two trains, the broad one slower. A pond has no direction: they cross.
    vec2 broad = mix(vec2(11.0, 7.0), vec2(2.1, 2.7), s.pond);
    vec3 a = ffRiverWaves(uv, broad, 0.6 * run, time, pixel);
    vec3 b = s.pond > 0.5 ? ffRiverWaves(uv.yx + 17.3, broad * 2.1, 0.4 * run, time, pixel).xzy
                          : ffRiverWaves(uv + 3.7, broad * vec2(2.3, 2.6), run, time, pixel);
    // The strands a fall draws out along its way, finer and faster ones over coarse slow ones.
    float bank = abs(2.0 * uv.x - 1.0);
    vec3 streams = vec3_splat(0.5);
    float froth = 0.0;
    if (s.pond < 0.5)
    {
        streams = ffRiverWaves(uv + 0.05 * (a.x - 0.5), vec2(13.0, 1.0), 0.5 * run, time, pixel);
        vec3 strands = ffRiverWaves(uv + 0.03 * (b.x - 0.5), vec2(47.0, 5.0), 1.6 * run, time, pixel);
        vec3 spray = ffRiverWaves(uv, vec2(131.0, 29.0), 1.9 * run, time, pixel);
        froth = 0.45 * streams.x + 0.33 * strands.x + 0.22 * spray.x;
        streams.yz = 0.5 * strands.yz + 0.25 * spray.yz;
    }
    // White: a fall's strands, the churn under it, and flecks on fast level water.
    float churn = s.impact * smoothstep(0.3, 0.7, 0.6 * b.x + 0.4 * froth);
    float white = look.fall * smoothstep(0.36, 0.66, froth) + 0.9 * churn +
                  (1.0 - s.pond) * 0.12 * smoothstep(0.6, 0.8, froth);
    look.foam = clamp(paint.r * white + 0.08 * look.fall, 0.0, 1.0);
    // Level water ripples; a fall's relief is its strands.
    float strength = 2.0 * paint.g;
    look.slope = strength * ((1.0 - look.fall) * (0.05 + 0.05 * s.impact) * (a.yz + 0.7 * b.yz) +
                             look.fall * 0.09 * vec2(streams.y, 0.4 * streams.z));
    // Only a steep fall opens between its streams and frays at its sides.
    float open = smoothstep(0.55, 0.95, steep);
    float streaming = smoothstep(0.2, 0.42, froth) * (1.0 - smoothstep(0.82, 1.0, bank + 0.25 * (streams.x - 0.5)));
    look.cover = mix(1.0, streaming, open);
    return look;
}
