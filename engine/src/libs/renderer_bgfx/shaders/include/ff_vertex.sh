// Fixed-function vertex pipeline emulation, driven entirely by uniforms. Included by vs_ff.sc and, with
// FX_FF_LIT, by vs_ff_lit.sc: the variant for per-pixel lighting (src/effects/lighting.cpp), which also passes
// the view-space normal and position and the material colours to the fragment shader. Which lights it leaves
// to the fragment shader is decided on the CPU (their diffuse and specular colours arrive as zero here).
// FF_UNLIT (vs_ff_unlit.sc, draws without D3DRS_LIGHTING) leaves the lights and the material out of the
// program, so bgfx's GL backend does not re-upload them (53 vec4) with every uniform change of an unlit draw.
// FF_SKIN (vs_ff*_skin.sc) skins GEOS::AVERTEX0 vertices (up to four bones) with the bone
// palette in s_vtex like the CPU kernel (src/libs/model/src/skinning.hpp), before world*view; with
// FX_FF_LIT v_normal.w carries the vertex's skin weight (0 for draws that are not skinned). The lit programs that are
// not skinned bend plants and tents in the wind (ff_sway.sh). FF_IMPOSTOR (vs_ff_lit_impostor.sc) draws an instanced
// impostor's quad, FF_FOLIAGE_MESH (vs_ff_lit_foliage.sc) an instanced mesh (ff_instances.sh); both pass their dither
// code in v_color1.a (fs_ff_pbr.sc). FF_PAINTED (vs_ff_lit_painted.sc): a painted ground's vertices
// (ff_painted_vertex.sh), lit per pixel only.
#include "storm_common.sh"

// World * view comes through bgfx's per-draw transform (u_model[0], bgfx::setTransform): changing it
// does not re-upload the uniforms below, which the GL backend does for any other uniform change.
uniform mat4 u_ffProj; // projection (or screen matrix for XYZRHW) with the D3D->backend clip fix-up
// [0] x: rhw  y: lighting  z: has diffuse  w: has specular
// [1] x: normalize normals  y: light count  z: range fog  w: has normal
// [2] x: diffuse source  y: ambient source  z: emissive source  w: specular source (0 material, 1 color0, 2 color1)
// [3] x: specular enable  y: material power  z: fog passthrough (0 = eye depth)  w: point size
// [4] x: point sprite  y: clip-to-window Y sign  zw: raster viewport origin in store pixels
// [5] xy: raster viewport size in store pixels (rounded like Device::new_view)  zw: min/max point pixels
// [6] xyz: point attenuation A/B/C  w: game viewport height when distance scaling enabled (0 otherwise)
uniform vec4 u_ffVs[7];
uniform vec4 u_ffClipPlane;   // view-space plane, all zero when disabled
// The effects' aerial fog (mode 5): [0] world up in view space (v_fog.w: the height above the eye), [1] the sun's
// horizontal direction in view space (v_fog.z: the cosine of the azimuth to it, fx_aerial.sh fxHazeColour)
uniform vec4 u_fxAerialAxes[2];
#if !defined(FF_UNLIT) && !defined(FF_PAINTED)
uniform vec4 u_ffMaterial[4]; // diffuse, ambient, specular, emissive
uniform vec4 u_ffAmbient;
uniform vec4 u_ffLightPos[8];      // view space xyz, w: type (1 point, 2 spot, 3 directional)
uniform vec4 u_ffLightDir[8];      // view space xyz (normalized), w: range
uniform vec4 u_ffLightDiffuse[8];
uniform vec4 u_ffLightAmbient[8];
uniform vec4 u_ffLightSpecular[8];
uniform vec4 u_ffLightAtt[8];      // att0, att1, att2, unused
#endif
// x: texcoord index  y: texgen (0 vertex, 1 normal, 2 position, 3 reflection)  z: transform count (0 off)  w: projected
#ifdef FX_FF_DYN
// The moving casters' sun shadows on this draw (fx_sun_map.sh): the static layer's uv and depth, and how far the
// surface faces the sun, go to the fragment shader.
uniform vec4 u_fxShadow[8];
vec3 ffShadowSpace(vec4 v)
{
    return vec3(dot(u_fxShadow[5], v), dot(u_fxShadow[6], v), dot(u_fxShadow[7], v));
}
#endif
uniform vec4 u_ffTexCfg[5];
uniform mat4 u_ffTexMtx[5];
#if defined(FF_IMPOSTOR) || defined(FF_FOLIAGE_MESH)
#define FF_INSTANCED 1
#include "ff_instances.sh"
#ifdef FF_FOLIAGE_MESH
#include "ff_sway.sh"
#endif
#elif defined(FF_PAINTED)
#include "ff_painted_vertex.sh"
#elif defined(FX_FF_LIT) && !defined(FF_SKIN)
#include "ff_sway.sh"
#endif

vec4 stageCoord(int i, vec4 t0, vec4 t1, vec4 t2, vec4 t3, vec3 P, vec3 N)
{
    vec4 cfg = u_ffTexCfg[i];
    vec4 src;
    if (cfg.y < 0.5)
    {
        if (cfg.x < 0.5) src = t0;
        else if (cfg.x < 1.5) src = t1;
        else if (cfg.x < 2.5) src = t2;
        else src = t3;
    }
    else if (cfg.y < 1.5) src = vec4(N, 1.0);
    else if (cfg.y < 2.5) src = vec4(P, 1.0);
    else src = vec4(reflect(normalize(P), N), 1.0);
    if (cfg.z > 0.5)
    {
        src = mul(u_ffTexMtx[i], src);
        if (cfg.w > 0.5 && cfg.z < 3.5) src.w = cfg.z < 2.5 ? src.y : src.z;
    }
    return src;
}

#ifdef FF_SKIN
#include "ff_skin.sh"
#endif

void main()
{
#ifdef FF_SKIN
    vec4 r0 = blendedRow(i_data0.xy, 0, a_indices, a_weight);
    vec4 r1 = blendedRow(i_data0.xy, 1, a_indices, a_weight);
    vec4 r2 = blendedRow(i_data0.xy, 2, a_indices, a_weight);
    vec3 modelPos = skinPoint(r0, r1, r2, a_position.xyz);
    vec3 modelNormal = skinPoint(r0, r1, r2, a_normal);
    // How much of the vertex the bones whose skin shows move (head, neck, hands) and how much the torso and arm bones
    // move it (skin or clothes: the atlas's colour decides), 0..255 each, as skin + 256 * torso in the weights' fourth
    // component (model gpu_skinning.hpp, storm/render/skinned_vertex.hpp SkinShares); the characters' relief fades out
    // by them (ff_fragment.sh).
    float torsoShare = floor(a_weight.w / 256.0);
    float skinWeight = (a_weight.w - 256.0 * torsoShare) / 255.0;
    float torsoWeight = torsoShare / 255.0;
#else
    float skinWeight = 0.0;
    float torsoWeight = 0.0;
    vec3 modelPos = a_position.xyz;
    vec3 modelNormal = a_normal;
#endif
#ifdef FF_PAINTED
    // Its colours are the painting's numbers.
    vec4 diffuse = vec4_splat(1.0);
    vec4 specular = vec4_splat(0.0);
#else
    vec4 diffuse = u_ffVs[0].z > 0.5 ? D3DCOLOR_TO_RGBA(a_color0) : vec4_splat(1.0);
    vec4 specular = u_ffVs[0].w > 0.5 ? D3DCOLOR_TO_RGBA(a_color1) : vec4_splat(0.0);
#endif
    vec3 P = vec3_splat(0.0);
    vec3 N = vec3(0.0, 0.0, 1.0);
#ifdef FF_INSTANCED
    vec3 instanceNormal = N;
    float instanceFade = 1.0;
#endif
#ifdef FF_IMPOSTOR
    vec4 impostorUv = vec4(0.0, 0.0, 0.0, 1.0);
#endif
    if (u_ffVs[0].x > 0.5)
    {
        float w = abs(a_position.w) > 1e-12 ? 1.0 / a_position.w : 1.0;
        vec4 clip = mul(u_ffProj, vec4(a_position.xyz, 1.0));
        gl_Position = clip * w;
        v_fog = vec4(0.0, 1.0, 0.0, 0.0);
#ifdef FX_FF_DYN
        v_shadow = vec4(0.0, 0.0, 0.0, 0.0);
#endif
#ifdef FX_FF_LIT
        v_normal = vec4(0.0, 0.0, -1.0, 0.0);
        v_position = vec4_splat(0.0);
        v_matDiffuse = vec4_splat(0.0);
        v_matAmbient = vec4_splat(0.0);
#endif
    }
    else
    {
#ifdef FF_IMPOSTOR
        vec4 viewPos;
        ffImpostor(a_position.xy, i_data0, i_data1, viewPos, instanceNormal, impostorUv, instanceFade);
#elif defined(FF_FOLIAGE_MESH)
        vec4 viewPos;
        modelPos = ffFoliageSway(modelPos, modelNormal, a_texcoord2, i_data0, i_data1, i_data2);
        ffFoliageMesh(modelPos, modelNormal, i_data0, i_data1, i_data2, viewPos, instanceNormal, instanceFade);
#elif defined(FX_FF_LIT) && !defined(FF_SKIN) && !defined(FF_PAINTED)
        float swayNormal;
        vec3 swayView = ffSway(modelPos, modelNormal, D3DCOLOR_TO_RGBA(a_color0), a_texcoord1.xy,
                               length(mul(u_model[0], vec4(1.0, 0.0, 0.0, 0.0)).xyz), swayNormal);
        modelPos += modelNormal * swayNormal;
        vec4 viewPos = mul(u_model[0], vec4(modelPos, 1.0));
        viewPos.xyz += swayView;
#else
        vec4 viewPos = mul(u_model[0], vec4(modelPos, 1.0));
#endif
        P = viewPos.xyz;
        gl_Position = mul(u_ffProj, viewPos);
#ifdef FF_INSTANCED
        N = instanceNormal;
        // An instance outside its band is not rasterised at all.
        if (instanceFade <= 0.0 || instanceFade >= 3.0)
            gl_Position = vec4(0.0, 0.0, 0.0, 0.0);
#else
        if (u_ffVs[1].w > 0.5)
        {
            N = mul(u_model[0], vec4(modelNormal, 0.0)).xyz;
            if (u_ffVs[1].x > 0.5) N = normalize(N);
        }
#endif
        float fogDepth = u_ffVs[1].z > 0.5 ? length(P) : abs(P.z);
        if (u_ffVs[3].z > 0.5) fogDepth = specular.a; // fog enabled without a mode: the factor comes with the vertex
        float clipDist = dot(u_ffClipPlane.xyz, P) + u_ffClipPlane.w;
        if (dot(u_ffClipPlane, u_ffClipPlane) == 0.0) clipDist = 1.0;
        float rise = dot(P, u_fxAerialAxes[0].xyz);
        vec3 level = P - rise * u_fxAerialAxes[0].xyz;
        v_fog = vec4(fogDepth, clipDist, dot(level, u_fxAerialAxes[1].xyz) / max(length(level), 1e-3), rise);
#ifdef FX_FF_DYN
        // Facing the sun; a vertex without a usable normal (none, or a zero one) counts as facing it.
        float facing = 1.0;
        if (u_ffVs[1].w > 0.5 && dot(N, N) > 1e-8)
            facing = clamp(ffShadowSpace(vec4(normalize(N), 0.0)).z * u_fxShadow[2].w, 0.0, 1.0);
        v_shadow = vec4(ffShadowSpace(vec4(P, 1.0)).xyz, facing);
#endif
#ifdef FX_FF_LIT
        v_normal = vec4(N, skinWeight); // w: the skin weight (ff_fragment.sh ffSkin)
        v_position = vec4(P, torsoWeight); // w: the torso weight (ff_fragment.sh)
        v_matDiffuse = vec4_splat(0.0);
        v_matAmbient = vec4_splat(0.0);
#endif
#if !defined(FF_UNLIT) && !defined(FF_PAINTED)
        if (u_ffVs[0].y > 0.5)
        {
            vec4 matDiffuse = u_ffVs[2].x < 0.5 ? u_ffMaterial[0] : (u_ffVs[2].x < 1.5 ? diffuse : specular);
            vec4 matAmbient = u_ffVs[2].y < 0.5 ? u_ffMaterial[1] : (u_ffVs[2].y < 1.5 ? diffuse : specular);
            vec4 matEmissive = u_ffVs[2].z < 0.5 ? u_ffMaterial[3] : (u_ffVs[2].z < 1.5 ? diffuse : specular);
            vec4 matSpecular = u_ffVs[2].w < 0.5 ? u_ffMaterial[2] : (u_ffVs[2].w < 1.5 ? diffuse : specular);
            vec3 accDiffuse = vec3_splat(0.0);
            vec3 accAmbient = u_ffAmbient.rgb;
            vec3 accSpecular = vec3_splat(0.0);
            int count = int(u_ffVs[1].y + 0.5);
            for (int i = 0; i < count; ++i)
            {
                vec3 L;
                float att = 1.0;
                if (u_ffLightPos[i].w > 2.5)
                {
                    L = -u_ffLightDir[i].xyz;
                }
                else
                {
                    vec3 d = u_ffLightPos[i].xyz - P;
                    float dist = length(d);
                    L = d / max(dist, 1e-6);
                    att = dist > u_ffLightDir[i].w ? 0.0
                        : 1.0 / max(u_ffLightAtt[i].x + u_ffLightAtt[i].y * dist + u_ffLightAtt[i].z * dist * dist, 1e-6);
                }
                float ndl = max(dot(N, L), 0.0);
                accAmbient += att * u_ffLightAmbient[i].rgb;
                accDiffuse += att * ndl * u_ffLightDiffuse[i].rgb;
                if (u_ffVs[3].x > 0.5 && ndl > 0.0)
                {
                    vec3 H = normalize(L + vec3(0.0, 0.0, -1.0));
                    accSpecular += att * pow(max(dot(N, H), 0.0), max(u_ffVs[3].y, 1e-4)) * u_ffLightSpecular[i].rgb;
                }
            }
            vec3 lit = matEmissive.rgb + matAmbient.rgb * accAmbient + matDiffuse.rgb * accDiffuse;
            diffuse = vec4(clamp(lit, 0.0, 1.0), clamp(matDiffuse.a, 0.0, 1.0));
#ifdef FX_FF_LIT
            v_matDiffuse = matDiffuse;
            v_matAmbient = matAmbient;
#endif
            specular = vec4(clamp(matSpecular.rgb * accSpecular, 0.0, 1.0), specular.a);
        }
#endif
    }
#ifdef FF_INSTANCED
    specular.a = instanceFade;
#endif
#ifdef FF_IMPOSTOR
    vec4 texcoord0 = impostorUv;
#else
    vec4 texcoord0 = a_texcoord0;
#endif
    v_color0 = diffuse;
    v_color1 = specular;
    v_texcoord0 = stageCoord(0, texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, P, N);
    v_texcoord1 = stageCoord(1, texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, P, N);
#ifdef FF_PAINTED
    v_texcoord2 = a_color0;
    v_texcoord3 = ffPaintedLayers(a_color1.xy);
    v_texcoord4 = vec4(a_texcoord2.xy, a_texcoord3.xy);
    v_matDiffuse = ffPaintedRoads(a_color1.zw);
#else
    v_texcoord2 = stageCoord(2, texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, P, N);
    v_texcoord3 = stageCoord(3, texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, P, N);
    v_texcoord4 = stageCoord(4, texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, P, N);
#endif
    // D3D9 point sizes: constant pixels, or viewport height * camera-space size / sqrt(A+B*d+C*d*d).
    // The input and limits already include the store/display scale, so viewport height here is the game's.
    float pointSize = u_ffVs[3].w;
    if (u_ffVs[6].w > 0.0)
    {
        float distance = length(P);
        pointSize *= u_ffVs[6].w * inversesqrt(max(dot(u_ffVs[6].xyz, vec3(1.0, distance, distance * distance)), 1e-12));
    }
    pointSize = clamp(pointSize, u_ffVs[5].z, max(u_ffVs[5].w, u_ffVs[5].z));
    gl_PointSize = pointSize;
    // Carry the actual window-space point centre, including an inset/scaled viewport. Vulkan's compiler
    // inverts clip Y on export; GL's render-target projection already includes its corresponding flip.
    if (u_ffVs[4].x > 0.5)
    {
        vec2 centre = u_ffVs[4].zw + (gl_Position.xy / gl_Position.w * vec2(1.0, u_ffVs[4].y) * 0.5 + 0.5) * u_ffVs[5].xy;
        vec4 pointCoord = vec4(centre, pointSize, 1.0);
        v_texcoord0 = pointCoord;
        v_texcoord1 = pointCoord;
        v_texcoord2 = pointCoord;
        v_texcoord3 = pointCoord;
        v_texcoord4 = pointCoord;
    }
}
