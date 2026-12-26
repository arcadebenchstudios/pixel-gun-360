#version 450
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_uv;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out float v_fog;

layout(push_constant) uniform Push {
	mat4 mvp;
	vec4 fog_params; // x = start, y = inv_range, z = enabled (0 or 1), w = unused
} pc;

void main()
{
	vec4 clip = pc.mvp * vec4(a_position, 1.0);
	gl_Position = clip;
	v_uv = a_uv;
	v_color = a_color;
	float f = (clip.w - pc.fog_params.x) * pc.fog_params.y;
	v_fog = clamp(f, 0.0, 1.0) * pc.fog_params.z;
}
