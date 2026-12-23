shader_type spatial;
render_mode diffuse_burley, specular_schlick_ggx;
// Крупная форма и нормали приходят из ядра. Здесь: плавный переход между уровнями детализации,
// цвет льда и мелкие неровности из бесшовных текстур.
uniform sampler2DArray nmap : filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D ground : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D cliff : filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec3 cam_pos;
instance uniform vec3 patch_off;
instance uniform vec3 patch_lod; // граница перехода к родителю, проявление 0..1, номер грани
instance uniform vec4 patch_tex; // слой карты нормалей, слой родителя, четверть родителя
instance uniform vec4 patch_tex2; // слой деда, сдвиг и масштаб внутри него
varying vec3 lp;
varying float morph;
varying float morph2;
varying float slope;

// Форма точки зависит только от расстояния до камеры, а не от того, участок какого уровня её рисует:
// поэтому замена участка на подробный или грубый не видна.
void vertex() {
	float d = distance((MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz, cam_pos);
	morph = max(smoothstep(0.6 * patch_lod.x, patch_lod.x, d), 1.0 - patch_lod.y);
	morph2 = smoothstep(1.2 * patch_lod.x, 2.0 * patch_lod.x, d);
	VERTEX += CUSTOM0.xyz * morph + CUSTOM1.xyz * morph2;
	slope = mix(mix(COLOR.r, COLOR.g, morph), COLOR.b, morph2) * 0.6;
	lp = VERTEX + patch_off;
}

mat3 face_axes(int f) { // столбцы: вдоль u, вдоль v, наружу — как в core/lod.cpp
	if (f == 0) return mat3(vec3(0.0, 0.0, -1.0), vec3(0.0, 1.0, 0.0), vec3(1.0, 0.0, 0.0));
	if (f == 1) return mat3(vec3(0.0, 0.0, 1.0), vec3(0.0, 1.0, 0.0), vec3(-1.0, 0.0, 0.0));
	if (f == 2) return mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 0.0, -1.0), vec3(0.0, 1.0, 0.0));
	if (f == 3) return mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(0.0, -1.0, 0.0));
	if (f == 4) return mat3(vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0));
	return mat3(vec3(-1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, -1.0));
}
vec3 read_normal(vec2 uv, vec2 dx, vec2 dy, float layer) {
	float t = float(textureSize(nmap, 0).x);
	vec2 e = textureGrad(nmap, vec3((uv * (t - 1.0) + 0.5) / t, layer), dx, dy).xy;
	vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x < 0.0 ? -1.0 : 1.0, n.y < 0.0 ? -1.0 : 1.0);
	return normalize(n);
}
// Текстура с трёх сторон. n и p — в осях грани (z наружу). Возвращает нормаль, в out — высоту и пятна.
// Стороны, которые почти не видны, не читаем: на ровном месте хватает одной из трёх.
vec3 detail(sampler2D tex, vec3 p, vec3 dx, vec3 dy, vec3 n, float k, out vec2 ha) {
	vec3 w = max(pow(abs(n), vec3(4.0)) - 0.02, 0.0);
	w /= w.x + w.y + w.z;
	vec3 r = vec3(0.0);
	ha = vec2(0.0);
	if (w.x > 0.0) {
		vec4 a = textureGrad(tex, p.yz, dx.yz, dy.yz);
		r += vec3(n.x, n.y + (a.x * 2.0 - 1.0) * k, n.z + (a.y * 2.0 - 1.0) * k) * w.x;
		ha += a.zw * w.x;
	}
	if (w.y > 0.0) {
		vec4 a = textureGrad(tex, p.xz, dx.xz, dy.xz);
		r += vec3(n.x + (a.x * 2.0 - 1.0) * k, n.y, n.z + (a.y * 2.0 - 1.0) * k) * w.y;
		ha += a.zw * w.y;
	}
	if (w.z > 0.0) {
		vec4 a = textureGrad(tex, p.xy, dx.xy, dy.xy);
		r += vec3(n.x + (a.x * 2.0 - 1.0) * k, n.y + (a.y * 2.0 - 1.0) * k, n.z) * w.z;
		ha += a.zw * w.z;
	}
	return normalize(r);
}

void fragment() {
	float d = length(VERTEX);
	mat3 fa = face_axes(int(patch_lod.z + 0.5));
	vec2 ux = dFdx(UV), uy = dFdy(UV);
	vec3 n = vec3(0.0);
	if (morph < 1.0) n += read_normal(UV, ux, uy, patch_tex.x) * (1.0 - morph);
	if (morph > 0.0 && morph2 < 1.0) n += read_normal(UV * 0.5 + patch_tex.zw, ux * 0.5, uy * 0.5, patch_tex.y) * morph * (1.0 - morph2);
	if (morph2 > 0.0) n += read_normal(UV * patch_tex2.w + patch_tex2.yz, ux * patch_tex2.w, uy * patch_tex2.w, patch_tex2.x) * morph2;
	n = normalize(n);
	vec3 p = lp * fa; // в оси грани
	vec3 dx = dFdx(p), dy = dFdy(p);

	// Пятна крупнее участка видны и с орбиты.
	// Три масштаба: повтор плитки не складывается в сетку, мелкий вдали гаснет. Размеры делят 65536 (период patch_off).
	float macro = 0.5 + (texture(ground, p.xy / 1024.0).w - 0.5) * 0.6 * (1.0 - smoothstep(2000.0, 9000.0, d))
			+ (texture(cliff, p.yx / 8192.0).w - 0.5) * 0.7 + (texture(ground, p.xy / 65536.0).w - 0.5) * 0.7;
	float s = smoothstep(0.06, 0.26, slope + (macro - 0.5) * 0.35);
	float far_k = 1.0 - smoothstep(900.0, 4000.0, d), near_k = 1.0 - smoothstep(60.0, 220.0, d);
	vec2 big = vec2(0.5), small = vec2(0.5);
	vec3 nd = n;
	if (far_k > 0.0) {
		vec2 g = vec2(0.5), c = vec2(0.5);
		vec3 ng = n, nc = n;
		if (s < 0.98) ng = detail(ground, p / 128.0, dx / 128.0, dy / 128.0, n, 0.55 * far_k, g);
		if (s > 0.02) nc = detail(cliff, p / 128.0, dx / 128.0, dy / 128.0, n, 0.8 * far_k, c);
		nd = normalize(mix(ng, nc, s));
		big = mix(vec2(0.5), mix(g, c, s), far_k);
	}
	if (near_k > 0.0) {
		vec2 g = vec2(0.5), c = vec2(0.5);
		vec3 ng = nd, nc = nd;
		if (s < 0.98) ng = detail(ground, p / 16.0, dx / 16.0, dy / 16.0, nd, 0.8 * near_k, g);
		if (s > 0.02) nc = detail(cliff, p / 32.0, dx / 32.0, dy / 32.0, nd, 0.8 * near_k, c);
		nd = normalize(mix(ng, nc, s));
		small = mix(vec2(0.5), mix(g, c, s), near_k);
	}
	vec3 snow = mix(vec3(0.40, 0.45, 0.50), vec3(0.66, 0.68, 0.70), smoothstep(0.25, 0.8, macro));
	vec3 ice = mix(vec3(0.20, 0.33, 0.43), vec3(0.42, 0.55, 0.63), clamp(macro * 1.6 - 0.3 + (big.x - 0.5) * 0.7, 0.0, 1.0));
	vec3 dust = vec3(0.34, 0.31, 0.28);
	ice = mix(ice, dust, smoothstep(0.52, 0.72, macro + (big.y - 0.5) * 0.5) * 0.75);
	vec3 col = mix(snow, ice, s);
	col *= (0.72 + 0.56 * big.x) * (0.80 + 0.40 * small.x) * (0.85 + 0.3 * big.y);
	ALBEDO = col;
	AO = clamp((0.45 + 1.1 * big.x) * (0.6 + 0.8 * small.x), 0.0, 1.0);
	AO_LIGHT_AFFECT = 0.15;
	NORMAL = normalize((VIEW_MATRIX * vec4(fa * nd, 0.0)).xyz);
	ROUGHNESS = mix(0.92, 0.42, s * (0.5 + 0.5 * big.x));
	SPECULAR = 0.35;
}
