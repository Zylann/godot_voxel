// Generated file

// clang-format off
const char *g_modifier_mesh_shader_snippet =
"\n"
"layout (set = 0, binding = 5) restrict readonly buffer ShapeParams {\n"
"	vec3 model_to_buffer_translation;\n"
"	// Returned for positions outside the baked box, already divided by the modifier scale.\n"
"	float outside_sd;\n"
"	vec3 model_to_buffer_scale;\n"
"	// Already divided by the modifier scale.\n"
"	float isolevel;\n"
"} u_shape_params;\n"
"\n"
"layout (set = 0, binding = 6) uniform sampler3D u_sd_buffer;\n"
"\n"
"float get_sd(vec3 pos) {\n"
"	const vec3 uv = u_shape_params.model_to_buffer_scale * (u_shape_params.model_to_buffer_translation + pos);\n"
"	if (any(lessThan(uv, vec3(0.0))) || any(greaterThanEqual(uv, vec3(1.0)))) {\n"
"		return u_shape_params.outside_sd;\n"
"	}\n"
"	return texture(u_sd_buffer, uv).r - u_shape_params.isolevel;\n"
"}\n"
"\n";
// clang-format on
