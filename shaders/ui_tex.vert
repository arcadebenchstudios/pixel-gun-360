#version 450
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_uv;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;

layout(push_constant) uniform Push {
	vec4 screen_scale; // x = 2/w, y = -2/h, z = -1, w = 1
} pc;

void main()
{
	vec2 ndc = a_position.xy * pc.screen_scale.xy + pc.screen_scale.zw;
	gl_Position = vec4(ndc.x, ndc.y, 0.0, 1.0);
	v_uv = a_uv;
	v_color = a_color;
}
