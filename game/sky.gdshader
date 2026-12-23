shader_type sky;
uniform vec3 ax = vec3(1.0, 0.0, 0.0);
uniform vec3 az = vec3(0.0, 0.0, 1.0);
uniform vec3 sun = vec3(0.0, 1.0, 0.0);
float hs(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
void sky() {
	vec3 d = normalize(vec3(dot(EYEDIR, ax), EYEDIR.y, dot(EYEDIR, az)));
	vec3 c = vec3(0.0);
	for (int i = 0; i < 2; i++) {
		float k = i == 0 ? 90.0 : 190.0;
		vec3 p = d * k, cell = floor(p);
		float r = hs(cell);
		if (r > 0.985) {
			vec3 q = cell + 0.3 + 0.4 * vec3(hs(cell + 1.0), hs(cell + 2.0), hs(cell + 3.0));
			float b = smoothstep(0.16, 0.0, length(p - q));
			c += b * (0.25 + 1.2 * hs(cell + 5.0)) * mix(vec3(1.0, 0.85, 0.7), vec3(0.75, 0.85, 1.0), hs(cell + 4.0));
		}
	}
	float s = dot(EYEDIR, sun);
	c += vec3(1.0, 0.96, 0.9) * (smoothstep(0.99996, 0.99998, s) * 30.0 + pow(max(s, 0.0), 1800.0) * 0.8);
	COLOR = c;
}
