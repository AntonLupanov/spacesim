shader_type spatial;
render_mode diffuse_burley, specular_schlick_ggx;
// Крупная форма приходит из ядра, здесь только цвет и мелкие неровности льда.
instance uniform vec3 patch_off;
instance uniform vec3 patch_up;
varying vec3 lp;
varying vec3 wn;

float h(ivec3 p) {
	uvec3 q = uvec3(p) * uvec3(1597334673u, 3812015801u, 2798796415u);
	uint n = (q.x ^ q.y ^ q.z) * 1597334673u;
	return float(n >> 8u) / 16777215.0;
}
// Шум с периодом 1024 м при длине волны-делителе: стыки участков не видны.
float n3(vec3 p, float wave) {
	p /= wave;
	int per = int(1024.0 / wave);
	vec3 f = fract(p);
	ivec3 i = ivec3(floor(p));
	f = f * f * (3.0 - 2.0 * f);
	ivec3 a = ((i % per) + per) % per;
	ivec3 b = (a + 1) % per;
	return mix(mix(mix(h(a), h(ivec3(b.x, a.y, a.z)), f.x), mix(h(ivec3(a.x, b.y, a.z)), h(ivec3(b.x, b.y, a.z)), f.x), f.y),
		mix(mix(h(ivec3(a.x, a.y, b.z)), h(ivec3(b.x, a.y, b.z)), f.x), mix(h(ivec3(a.x, b.y, b.z)), h(b), f.x), f.y), f.z);
}

void vertex() {
	lp = VERTEX + patch_off;
	wn = NORMAL;
}

void fragment() {
	float d = length(VERTEX);
	float near = 1.0 - smoothstep(250.0, 900.0, d);
	float mid = 1.0 - smoothstep(3000.0, 12000.0, d);
	float steep = 1.0 - clamp(dot(normalize(wn), patch_up), 0.0, 1.0);
	float big = n3(lp, 256.0) * 0.6 + n3(lp, 64.0) * 0.4;
	vec3 snow = vec3(0.62, 0.67, 0.72);
	vec3 ice = vec3(0.33, 0.47, 0.58);
	vec3 rock = vec3(0.30, 0.31, 0.34);
	float s = smoothstep(0.10, 0.42, steep + (big - 0.5) * 0.22 * mid);
	vec3 col = mix(snow, mix(ice, rock, smoothstep(0.35, 0.65, big)), s);
	float bump = n3(lp, 16.0) * 1.6;
	if (near > 0.0) {
		bump += near * (n3(lp, 4.0) * 0.5 + n3(lp, 1.0) * 0.12);
	}
	bump *= mid;
	col *= 0.86 + 0.28 * mix(0.5, clamp(bump / 2.0, 0.0, 1.0), mid);
	// Наклон нормали из производных высоты неровностей на экране.
	vec3 dx = dFdx(VERTEX), dy = dFdy(VERTEX);
	vec3 r1 = cross(dy, NORMAL), r2 = cross(NORMAL, dx);
	float det = dot(dx, r1);
	vec3 g = sign(det) * (dFdx(bump) * r1 + dFdy(bump) * r2);
	NORMAL = normalize(abs(det) * NORMAL - g * 0.55);
	ALBEDO = col;
	ROUGHNESS = mix(0.95, 0.55, s);
	SPECULAR = 0.3;
}
