$input v_color0, v_texcoord0
// A game picture (straight alpha) with its own rounded corners and share of grey (game_image.cpp): what a clip mask
// and a grayscale filter would draw, without a stencil pass or an offscreen layer per picture.
#include <bgfx_shader.sh>
SAMPLER2D(s_ui_tex, 0);
uniform vec4 u_ui_picture[4]; // texture coordinate to the element's pixels (xy scale, zw offset), its box (xy centre,
                              // zw half size), the corner radii (tl tr br bl), x the share of grey

void main()
{
    vec4 texel = texture2D(s_ui_tex, v_texcoord0);
    vec2 p = v_texcoord0 * u_ui_picture[0].xy + u_ui_picture[0].zw - u_ui_picture[1].xy;
    vec4 radii = u_ui_picture[2];
    float r = p.x > 0.0 ? (p.y > 0.0 ? radii.z : radii.y) : (p.y > 0.0 ? radii.w : radii.x);
    vec2 q = abs(p) - u_ui_picture[1].zw + r;
    float inside = r > 0.0 ? clamp(0.5 - (min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r), 0.0, 1.0) : 1.0;
    float luma = dot(texel.rgb, vec3(0.2126, 0.7152, 0.0722)); // as the grayscale filter weighs it
    vec3 colour = mix(texel.rgb, vec3_splat(luma), u_ui_picture[3].x);
    gl_FragColor = v_color0 * vec4(colour * texel.a, texel.a) * inside;
}
