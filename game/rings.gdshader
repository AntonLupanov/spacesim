shader_type spatial;
render_mode cull_disabled, unshaded, shadows_disabled;
uniform vec3 sun = vec3(0.0, 1.0, 0.0);
uniform sampler2D ring_tex : filter_linear_mipmap_anisotropic, repeat_disable;
varying vec3 p;
void vertex() { p = VERTEX; }
void fragment() {
	float r = length(p.xz);
	float a = texture(ring_tex, vec2(0.5, (r - 1.2) / 1.1)).r * step(1.2, r) * step(r, 2.3);
	float along = dot(p, sun);
	float sh = along < 0.0 ? smoothstep(0.985, 1.015, length(p - sun * along)) : 1.0; // тень планеты на кольцах
	ALBEDO = mix(vec3(0.55, 0.47, 0.37), vec3(0.88, 0.80, 0.68), a) * (0.01 + 0.8 * sh);
	// С ребра кольца тоньше пикселя: гасим, чтобы не было пунктира.
	ALPHA = a * smoothstep(0.002, 0.02, abs(dot(NORMAL, VIEW)));
}
