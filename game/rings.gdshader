shader_type spatial;
render_mode cull_disabled, unshaded, shadows_disabled;
uniform vec3 sun = vec3(0.0, 1.0, 0.0);
varying vec3 p;
void vertex() { p = VERTEX; }
void fragment() {
	// Радиусы в долях радиуса Сатурна: C, B, щель Кассини, A.
	float r = length(p.xz);
	float a = smoothstep(1.24, 1.28, r) * 0.22 + smoothstep(1.52, 1.54, r) * 0.65;
	a *= 1.0 - 0.9 * smoothstep(1.94, 1.95, r) * (1.0 - smoothstep(2.02, 2.03, r));
	a *= 1.0 - smoothstep(2.26, 2.27, r);
	a *= 0.75 + 0.25 * sin(r * 160.0) * sin(r * 57.0);
	vec3 m = p;
	float along = dot(m, sun);
	float sh = along < 0.0 ? smoothstep(0.98, 1.02, length(m - sun * along)) : 1.0;
	ALBEDO = vec3(0.80, 0.72, 0.58) * (0.04 + 0.7 * sh);
	ALPHA = clamp(a, 0.0, 1.0);
}
