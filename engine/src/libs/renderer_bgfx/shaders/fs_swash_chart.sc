// The swash's chart (src/effects/swash_chart.cpp): the water running up the shore's ground and back near the camera,
// as Caribbean Legend's swash models it, one step a frame from the chart of the last frame. Three blocks of rows of
// one texture, the same texels each: [0] the surface (water and ground heights above the still level, foam mass,
// 1) times the column's coverage, [1] the motion (last mass, last film depth, film depth, speed up the shore) times
// the coverage, [2] the parcels' launches (ages of the newest and of the one before, the shoreward direction xz at
// the newest). A pixel finds its column and block from gl_FragCoord.
#include "storm_common.sh"
#include "sea_noise.sh"

SAMPLER2D(s_swashPrevious, 0); // the last chart (u_swash[1].z 1)
SAMPLER2D(s_swashWater, 1);    // vs_swash_water: height above the still level (far below: no water), coverage, shoreward
SAMPLER2D(s_swashSurf, 2);     // the breakers' phase without the clock's whole turns, their lull
SAMPLER2D(s_swashGround, 3);   // the shore's ground (world y; -65504 none) over its own square
// [0] xy the chart's square (world x, z of its smallest corner), z its side, w its texels along a side
// [1] xy the last chart's texel for texel 0 of this one, z 1 = there is a last chart, w the frame's seconds
// [2] xy the ground's square (world x, z of its smallest corner), z 1 / its side, w the still level (world y)
// [3] xyz the camera (world), w the reach (metres)
// [4] x the breakers' height, y the clock's part of their phase, z the foam's lifetime (seconds)
uniform vec4 u_swash[5];

#define SWASH_NO_GROUND -60000.0

float swashGround(vec2 world)
{
    vec2 uv = (world - u_swash[2].xy) * u_swash[2].z;
    if (any(lessThan(uv, vec2_splat(0.0))) || any(greaterThanEqual(uv, vec2_splat(1.0))))
        return -65504.0;
    float h = texture2DLod(s_swashGround, uv, 0.0).r;
    return h > SWASH_NO_GROUND ? h - u_swash[2].w : -65504.0;
}

// The last chart at its continuous texel `t` (of this chart's texels; centres at + 0.5), block `block`: filtered,
// held half a texel inside its square.
vec4 swashLast(vec2 t, float block)
{
    float n = u_swash[0].w;
    vec2 uv = clamp((t + u_swash[1].xy) / n, vec2_splat(0.5 / n), vec2_splat(1.0 - 0.5 / n));
    return texture2DLod(s_swashPrevious, vec2(uv.x, (uv.y + block) / 3.0), 0.0);
}

bool swashHeld(vec2 texel)
{
    vec2 t = texel + u_swash[1].xy;
    return u_swash[1].z > 0.5 && all(greaterThanEqual(t, vec2_splat(0.0))) && all(lessThan(t, vec2_splat(u_swash[0].w)));
}

void main()
{
    float n = u_swash[0].w;
    vec2 texel = floor(vec2(gl_FragCoord.x, mod(gl_FragCoord.y, n)));
    float block = floor(gl_FragCoord.y / n);
    vec2 centre = texel + 0.5;
    float cell = u_swash[0].z / n;
    vec2 world = u_swash[0].xy + centre * cell;
    float dt = u_swash[1].w;

    vec4 surface = vec4_splat(0.0), motion = vec4_splat(0.0), events = vec4_splat(0.0);
    float ground = swashGround(world);
    vec3 toCamera = vec3(world.x, ground + u_swash[2].w, world.y) - u_swash[3].xyz;
    // A texel beyond the reach supplies filtered donors at the edge.
    float reach = u_swash[3].w + cell;
    vec4 water4 = texture2DLod(s_swashWater, centre / n, 0.0);
    float water = water4.x;
    float coverage = smoothstep(0.0001, 0.2, water4.y);
    float gap = water - ground;
    bool held = swashHeld(texel);
    vec4 old = vec4_splat(0.0), lastMotion = vec4_splat(0.0);
    if (held)
    {
        old = swashLast(centre, 0.0);
        if (old.a > 0.001)
        {
            lastMotion = swashLast(centre, 1.0) / old.a;
            old.rgb /= old.a;
        }
    }
    if (ground > SWASH_NO_GROUND && dot(toCamera, toCamera) < reach * reach && coverage > 0.0 && gap <= 0.72 &&
        gap >= -1.0)
    {
        float stepTime = min(dt, 0.35);
        float rate = old.a > 0.001 ? (water - old.r) / max(dt, 0.001) : 0.0;
        float east = swashGround(world + vec2(cell, 0.0));
        float north = swashGround(world + vec2(0.0, cell));
        vec2 grade = vec2(east > SWASH_NO_GROUND ? east - ground : 0.0, north > SWASH_NO_GROUND ? north - ground : 0.0) /
                     cell;
        vec2 shoreward = water4.zw / max(length(water4.zw), 0.00001);
        float slope = clamp(dot(grade, shoreward), 0.025, 0.65);
        // The incoming breakers give the run-up its head where the open sea's waves are calmed: the sea's own phase.
        vec4 surf = texture2DLod(s_swashSurf, centre / n, 0.0);
        float phase = surf.x + u_swash[4].y;
        float tongue = seaValueNoise(world * 0.73 + vec2(0.17, -0.08) * sin(phase * 0.5));
        float bore = smoothstep(-0.2, 0.88, sin(phase)) * surf.y * clamp(water4.y, 0.0, 1.0);
        float runup = max(u_swash[4].x, 0.0) * bore * mix(0.72, 1.48, tongue);
        // Over the bare slope the broken bore runs on up as a thin sheet: its reach is held, the ground sets its width.
        float beach = smoothstep(0.0, 0.09, -gap);
        float forcing = gap + min(runup * (1.0 + 0.95 * beach), mix(0.35, 0.52, beach));
        float desired = clamp(rate / (slope + 0.06), -1.8, 2.4) * mix(0.82, 1.15, tongue);
        if (gap < 0.0)
            desired -= smoothstep(0.0, 0.16, -gap) * min(0.35 + slope * 2.2, 1.2);
        desired += min(runup * 6.0, 1.3) * max(cos(phase), 0.0);
        float speed = mix(lastMotion.w, desired, 1.0 - exp(-3.8 * stepTime));
        vec2 direction = shoreward;
        if (speed < 0.0)
        {
            vec2 uphill = shoreward + 0.75 * grade / max(length(grade), 0.10);
            direction = uphill / max(length(uphill), 0.01);
        }
        vec2 trace = -speed * direction * stepTime;
        vec4 donor = old, carried = lastMotion;
        if (held && dot(trace, trace) > 0.0000001)
        {
            donor = swashLast(centre + trace / cell, 0.0);
            if (donor.a > 0.001)
            {
                carried = swashLast(centre + trace / cell, 1.0) / donor.a;
                donor.rgb /= donor.a;
            }
            else
            {
                donor = vec4_splat(0.0);
                carried = vec4_splat(0.0);
            }
        }
        float film = max(gap, min(forcing, 0.10));
        float foam = 0.0;
        if (donor.a > 0.001)
        {
            // A draining sheet keeps its surface over the step and loses head as it climbs; a cell just bared keeps
            // its signed head too (snapped to the sea's level it drew square holes).
            float head = carried.z + clamp(donor.g - ground, -0.14, 0.08);
            float residual = min(head, 0.12) - stepTime * (0.060 + max(-speed, 0.0) * 0.035);
            if (donor.b > 0.004 && residual > -0.18)
                film = max(film, residual);
            float mobile = smoothstep(-0.02, 0.045, film);
            float concentration = mix(old.b, donor.b, mix(0.17, 1.0, mobile));
            foam = concentration * exp(-stepTime * mix(2.4, 1.30, mobile) / max(abs(u_swash[4].z), 0.001));
        }
        float shoal = smoothstep(-0.018, 0.018, film) * (1.0 - smoothstep(0.14, 0.55, gap));
        float advancing = max(smoothstep(0.012, 0.24, rate), bore);
        float aeration = shoal * (0.27 + 0.73 * advancing) * mix(0.70, 1.0, tongue);
        // Air goes in while the bore reaches the ground; after it only the carried, fading foam is left.
        float incoming = smoothstep(0.0, 0.045, forcing) * smoothstep(0.07, 0.65, bore);
        aeration += (1.0 - aeration) * beach * incoming * 0.90;
        if (old.a <= 0.001)
            foam = shoal * 0.28;
        foam += max(aeration - foam, 0.0) * (1.0 - exp(-8.0 * stepTime));
        surface = vec4(water, ground, foam, 1.0) * coverage;
        vec2 before = old.a > 0.001 ? vec2(old.b, lastMotion.z) : vec2(0.0, gap);
        motion = vec4(before, film, speed) * coverage;
        // A parcel sets off where the water rose over the ground since the last frame, at most every 0.75 s; the
        // ages grow and end at 24 s.
        if (surface.a > 0.001 && held)
        {
            events = swashLast(centre, 2.0);
            events.xy += step(vec2_splat(0.00001), events.xy) * dt;
            events.xy *= vec2(lessThan(events.xy, vec2_splat(24.0)));
            vec4 last = swashLast(centre, 0.0);
            if (last.a > 0.001 && last.r / last.a < ground && water >= ground && (events.x == 0.0 || events.x > 0.75))
            {
                events.y = events.x;
                events.x = 0.001;
                events.zw = shoreward;
            }
        }
    }
    gl_FragColor = block < 0.5 ? surface : (block < 1.5 ? motion : events);
}
