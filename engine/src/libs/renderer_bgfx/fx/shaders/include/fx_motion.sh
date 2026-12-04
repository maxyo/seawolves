// A pixel's motion since the previous frame, in texture coordinates of the scene picture: where its surface was then,
// minus where it is now without the jitter (the upscaler's motion vector). `uv`: the pixel's texture coordinates
// (gl_FragCoord over the target's size: the same on both backends); `clipZ`: its depth as the vertex shader's clip
// space has it; `ySign`: -1 where the backend turns the vertex shader's y over (Vulkan), else 1; `jitterUv`: the
// frame's jitter in texture coordinates; `motion`: fx::MotionMatrix. The CPU check fx/tests/motion_check.cpp includes
// this file.
vec2 fxMotionUv(vec2 uv, float clipZ, float ySign, vec2 jitterUv, mat4 motion)
{
    vec4 previous = mul(motion, vec4(uv.x * 2.0 - 1.0, ySign * (uv.y * 2.0 - 1.0), clipZ, 1.0));
    vec2 previousUv = vec2(previous.x / previous.w, ySign * previous.y / previous.w) * 0.5 + 0.5;
    return previousUv - (uv - jitterUv);
}
