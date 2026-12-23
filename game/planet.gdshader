shader_type spatial;
uniform bool banded = true;
varying vec3 p;
void vertex() { p = normalize(VERTEX); }
void fragment() {
	float y = p.y;
	float b = 0.5 + 0.22 * sin(y * 23.0) + 0.14 * sin(y * 51.0 + 1.0) + 0.08 * sin(y * 97.0);
	vec3 a = mix(vec3(0.62, 0.48, 0.32), vec3(0.93, 0.83, 0.64), b);
	ALBEDO = banded ? mix(a, vec3(0.6, 0.6, 0.55), smoothstep(0.75, 1.0, abs(y))) : vec3(0.6);
	ROUGHNESS = 1.0;
	SPECULAR = 0.0;
}
