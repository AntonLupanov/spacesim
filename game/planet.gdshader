shader_type spatial;
render_mode unshaded;
uniform bool banded = false;
uniform sampler2D bands : source_color, filter_linear_mipmap, repeat_disable;
uniform sampler2D ring_tex : filter_linear_mipmap, repeat_disable;
uniform vec3 sun = vec3(0.0, 1.0, 0.0);
varying vec3 p;
void vertex() { p = normalize(VERTEX); }
void fragment() {
	vec3 n = normalize(p);
	vec3 sw = banded ? sun : normalize((INV_VIEW_MATRIX * vec4(0.0, 0.0, 1.0, 0.0)).xyz);
	float mu = dot(n, sw);
	if (banded) {
		float lon = atan(n.z, n.x), lat = asin(n.y);
		// Лёгкая волнистость границ полос.
		lat += 0.004 * sin(lon * 23.0 + n.y * 40.0) + 0.0025 * sin(lon * 61.0 - n.y * 90.0);
		vec3 c = texture(bands, vec2(0.5, lat / PI + 0.5)).rgb;
		c = mix(c, vec3(0.50, 0.55, 0.52), smoothstep(1.05, 1.45, abs(lat)));
		float light = smoothstep(-0.03, 0.12, mu) * pow(clamp(mu, 0.0, 1.0), 0.65);
		// Тень колец на планете.
		if (abs(sun.y) > 0.01) {
			float t = -n.y / sun.y;
			if (t > 0.0) {
				float r = length((n + sun * t).xz);
				if (r > 1.2 && r < 2.3) light *= 1.0 - 0.85 * texture(ring_tex, vec2(0.5, (r - 1.2) / 1.1)).r;
			}
		}
		float view = clamp(dot(normalize(NORMAL), normalize(VIEW)), 0.0, 1.0);
		ALBEDO = c * (light * mix(0.55, 1.0, pow(view, 0.45)) * 0.95 + 0.006);
	} else {
		ALBEDO = vec3(0.45) * clamp(mu, 0.02, 1.0);
	}
}
