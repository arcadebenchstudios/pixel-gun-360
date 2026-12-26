#version 450
layout(location = 0) in vec2 a_uv;
layout(location = 1) in vec4 a_color;
layout(location = 2) in float a_fog;
layout(location = 3) in vec2 a_uv2;

layout(location = 0) out vec4 o_color;

layout(set = 0, binding = 0) uniform sampler2D u_atlas;
layout(set = 0, binding = 1) uniform sampler2D u_lightmap;

layout(push_constant) uniform Push {
	vec4 fog_color; // w = has_lightmap (0 or 1)
} pc;

void main()
{
	vec4 tex = texture(u_atlas, a_uv);
	float alpha = tex.a * a_color.a;
	if (alpha < 0.25)
		discard;
	vec3 lm = texture(u_lightmap, a_uv2).rgb;
	vec3 shade = mix(vec3(1.0), lm * 1.65, pc.fog_color.w);
	vec3 rgb = tex.rgb * a_color.rgb * shade;
	rgb = mix(rgb, pc.fog_color.rgb, a_fog);
	o_color = vec4(rgb, alpha);
}
