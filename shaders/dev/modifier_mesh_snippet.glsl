#[compute]
#version 450

// <SNIPPET>

layout (set = 0, binding = 5) restrict readonly buffer ShapeParams {
	vec3 model_to_buffer_translation;
	// Returned for positions outside the baked box, already divided by the modifier scale.
	float outside_sd;
	vec3 model_to_buffer_scale;
	// Already divided by the modifier scale.
	float isolevel;
} u_shape_params;

layout (set = 0, binding = 6) uniform sampler3D u_sd_buffer;

float get_sd(vec3 pos) {
	const vec3 uv = u_shape_params.model_to_buffer_scale * (u_shape_params.model_to_buffer_translation + pos);
	if (any(lessThan(uv, vec3(0.0))) || any(greaterThanEqual(uv, vec3(1.0)))) {
		return u_shape_params.outside_sd;
	}
	return texture(u_sd_buffer, uv).r - u_shape_params.isolevel;
}

// </SNIPPET>

void main() {}
