shader_type canvas_item;

// The Blue Eclipse: a star field, a sun with a streaming corona and the moon
// that covers it. Nothing here reads TIME, so a settled scene costs no redraws
// (the career screens run in low-processor mode); the script animates `cover`.

uniform vec2 size = vec2(1280.0, 720.0);
uniform vec2 center = vec2(0.68, 0.42);   // of the rect
uniform float radius = 0.2;               // of the rect's height
uniform float cover : hint_range(0.0, 1.0) = 1.0;  // 0 moon away, 1 totality
uniform float glow : hint_range(0.0, 2.0) = 1.0;
uniform float stars : hint_range(0.0, 1.0) = 1.0;
uniform vec3 night : source_color = vec3(0.039, 0.035, 0.208);
uniform vec3 base : source_color = vec3(0.059, 0.055, 0.278);
uniform vec3 haze : source_color = vec3(0.314, 0.314, 0.506);
uniform vec3 pale : source_color = vec3(0.949, 0.957, 1.0);
uniform vec3 ice : source_color = vec3(0.541, 0.831, 1.0);

float hash(vec2 p) {
	p = fract(p * vec2(123.34, 456.21));
	p += dot(p, p + 45.32);
	return fract(p.x * p.y);
}

float noise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

void fragment() {
	vec2 px = UV * size;
	vec2 p = (px - center * size) / size.y;
	float d = length(p) / radius;
	vec2 dir = p / max(length(p), 1e-4);

	vec3 col = mix(night, base, smoothstep(0.0, 1.1, UV.y));
	col += haze * 0.34 * glow * exp(-max(d - 1.0, 0.0) * 0.62);

	// Stars fade near the light.
	vec2 cell = floor(px / 26.0);
	float s = hash(cell);
	vec2 at = (cell + 0.2 + 0.6 * vec2(hash(cell + 7.1), hash(cell + 3.7))) * 26.0;
	float star = smoothstep(1.5, 0.2, length(px - at)) * step(0.9, s) * (0.25 + 0.75 * hash(cell + 1.3));
	col += pale * star * stars * smoothstep(1.2, 3.2, d);

	// Corona: long streamers sampled around the circle, so there is no seam.
	float streams = noise(dir * 3.1 + 11.0) * 0.55 + noise(dir * 8.0 + 3.0) * 0.3 + noise(dir * 21.0) * 0.15;
	float reach = mix(1.3, 5.4, streams * streams);
	float corona = exp(-max(d - 1.0, 0.0) * (4.6 / reach)) * step(0.97, d);
	float total = smoothstep(0.72, 1.0, cover);
	col += mix(ice, pale, exp(-max(d - 1.0, 0.0) * 2.4)) * corona * (0.18 + 0.62 * total) * glow;

	// Sun and moon.
	float aa = 1.5 / (radius * size.y);
	vec2 moon = p / radius - vec2(-1.55, 0.62) * (1.0 - cover);
	float moon_d = length(moon);
	float sun = 1.0 - smoothstep(1.0 - aa, 1.0 + aa, d);
	float shade = 1.0 - smoothstep(1.012 - aa, 1.012 + aa, moon_d);
	col = mix(col, pale, sun);
	vec3 dark = mix(night * 0.55, night * 1.25, smoothstep(0.2, 1.0, moon_d));
	col = mix(col, dark, shade * max(sun, smoothstep(0.88, 1.0, cover)));

	// The bright bead where the last light gets past the rim.
	vec2 bead_at = normalize(vec2(1.55, -0.62));
	float bead_d = length(p / radius - bead_at * 1.012);
	float bead = smoothstep(0.9, 0.985, cover);
	col += pale * bead * glow * (exp(-bead_d * 15.0) * 1.5 + exp(-bead_d * 3.4) * 0.3);

	// Dither: slow gradients band on 8-bit screens.
	col += (hash(px + 0.5) - 0.5) / 160.0;
	COLOR = vec4(col, 1.0);
}
