shader_type spatial;
uniform vec3 cam_pos;
varying vec3 op;
varying float tone;
void vertex() {
	vec3 c = MODEL_MATRIX[3].xyz;
	float size = length(MODEL_MATRIX[2].xyz);
	// Мелкие камни плавно вырастают ближе, крупные раньше: появление не бросается в глаза.
	float range = clamp(size * 260.0, 140.0, 850.0);
	VERTEX *= 1.0 - smoothstep(range * 0.7, range, distance(c, cam_pos));
	op = VERTEX * size;
	tone = fract(sin(float(INSTANCE_ID) * 12.9898) * 43758.5453);
}
void fragment() {
	float g = fract(sin(dot(floor(op * 9.0), vec3(12.9, 78.2, 37.7))) * 43758.5);
	ALBEDO = mix(vec3(0.42, 0.50, 0.56), vec3(0.66, 0.70, 0.73), tone) * (0.92 + 0.12 * g);
	ROUGHNESS = 0.75;
	SPECULAR = 0.35;
}
