#version 450
layout(location = 0) in vec2 a_uv;
layout(location = 1) in vec4 a_color;
layout(location = 2) in float a_fog;

layout(location = 0) out vec4 o_color;

layout(set = 0, binding = 0) uniform sampler2D u_atlas;

layout(push_constant) uniform Push {
	vec4 fog_color;
} pc;

void main()
{
	vec4 tex = texture(u_atlas, a_uv);
	float alpha = tex.a * a_color.a;
	if (alpha < 0.25)
		discard;
	vec3 rgb = tex.rgb * a_color.rgb;
	rgb = mix(rgb, pc.fog_color.rgb, a_fog);
	o_color = vec4(rgb, alpha);
}
