#version 450
layout(location = 0) in vec3 a_position; // xy in pixels, z ignored (0)
layout(location = 1) in vec4 a_color;

layout(location = 0) out vec4 v_color;

layout(push_constant) uniform Push {
	vec4 screen_scale; // x = 2/width, y = -2/height, z = -1, w = 1
} pc;

void main()
{
	vec2 ndc = a_position.xy * pc.screen_scale.xy + pc.screen_scale.zw;
	gl_Position = vec4(ndc.x, ndc.y, 0.0, 1.0);
	v_color = a_color;
}
