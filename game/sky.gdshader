shader_type sky;
uniform vec3 ax = vec3(1.0, 0.0, 0.0);
uniform vec3 az = vec3(0.0, 0.0, 1.0);
uniform vec3 sun = vec3(0.0, 1.0, 0.0);
float hs(vec3 p) {
	p = fract(p * vec3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}
float ns(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hs(i), hs(i + vec3(1, 0, 0)), f.x), mix(hs(i + vec3(0, 1, 0)), hs(i + vec3(1, 1, 0)), f.x), f.y),
		mix(mix(hs(i + vec3(0, 0, 1)), hs(i + vec3(1, 0, 1)), f.x), mix(hs(i + vec3(0, 1, 1)), hs(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
void sky() {
	vec3 d = normalize(vec3(dot(EYEDIR, ax), EYEDIR.y, dot(EYEDIR, az)));
	vec3 pole = normalize(vec3(0.45, 0.62, -0.64));
	float h = dot(d, pole);
	float cloud = ns(d * 7.0) * 0.4 + ns(d * 19.0) * 0.25 + ns(d * 47.0) * 0.2 + ns(d * 110.0) * 0.15;
	float band = exp(-h * h * 22.0) * smoothstep(0.25, 0.75, cloud + 0.12);
	float lane = smoothstep(0.42, 0.62, ns(d * 9.0 + 4.0) * 0.6 + ns(d * 24.0) * 0.4) * exp(-h * h * 130.0);
	vec3 c = vec3(0.013, 0.012, 0.0135) * band * (1.0 - 0.75 * lane); // Млечный Путь
	for (int i = 0; i < 3; i++) {
		float k = i == 0 ? 70.0 : (i == 1 ? 160.0 : 290.0);
		vec3 q = d * k, cell = floor(q);
		float r = hs(cell + float(i) * 17.0);
		if (r > (i == 2 ? 0.975 - 0.05 * band : 0.988)) {
			vec3 s = cell + 0.25 + 0.5 * vec3(hs(cell + 1.7), hs(cell + 5.1), hs(cell + 9.3));
			float b = smoothstep(0.0011 * k + 0.03, 0.0, length(q - s));
			float m = pow(hs(cell + 3.3), 4.0);
			c += b * (0.12 + (i == 0 ? 2.6 : 1.1) * m) * mix(vec3(1.0, 0.78, 0.60), vec3(0.72, 0.84, 1.0), hs(cell + 7.7));
		}
	}
	float s = dot(EYEDIR, sun);
	c += vec3(1.0, 0.96, 0.9) * (smoothstep(0.99995, 0.99998, s) * 40.0 + pow(max(s, 0.0), 2500.0) * 0.7 + pow(max(s, 0.0), 160.0) * 0.03);
	COLOR = c;
}
