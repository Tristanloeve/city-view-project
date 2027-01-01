#include "city_gl.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace city_view {

namespace {
constexpr float half_size = 3400.f;  // the detailed ground is 6.8 km square
constexpr int32_t shadow_size = 3072;

char const* const head = "#version 430 core\n";

// How much of a thing is standing: it rises at its birth year, sinks at its death year,
// and may depend on the city walls being gone (1) or standing (2), and on a piece of
// land that is only filled in once something is built there (life.w is its number).
char const* const life_fn = R"(
uniform float year, walls; uniform vec4 zones;
float alive(vec4 life) {
	float g = smoothstep(0., 1., (year - life.x) / 2.2 + .15) * (1. - smoothstep(0., 1., (year - life.y) / 1.2));
	if(life.z > .5 && life.z < 1.5) g *= 1. - walls;
	if(life.z > 1.5) g *= walls;
	if(life.w > .5) g *= smoothstep(.3, .95, zones[clamp(int(life.w + .5) - 1, 0, 3)]);
	return g;
}
)";

// How badly the spot p (x and z) was hit in the last war. Ruins are not in the town file:
// the houses in a scar are pressed down to broken walls, and rise again as it heals.
char const* const scar_fn = R"(
uniform vec4 scars[12]; uniform int scar_count;
float ruin(vec2 p) {
	float r = 0.;
	for(int i = 0; i < scar_count; ++i) r = max(r, scars[i].w * (1. - smoothstep(.6, 1., length(p - scars[i].xy) / scars[i].z)));
	return r;
}
)";

char const* const light_fn = R"(
uniform vec3 sun_dir, sun_col, hemi_up, hemi_down, sky_top, sky_low, eye;
uniform float night, time, fog_near, fog_far, snow, simple;
uniform mat4 shadow_vp;
uniform sampler2DShadow shadow_map;
float hh(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float ns(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3. - 2. * f); return mix(mix(hh(i), hh(i + vec2(1, 0)), f.x), mix(hh(i + vec2(0, 1)), hh(i + vec2(1, 1)), f.x), f.y); }
float shade(vec3 w, vec3 n) {
	vec4 s = shadow_vp * vec4(w + n * .9, 1.);
	vec3 q = s.xyz * .5 + .5;
	if(q.x < 0. || q.y < 0. || q.x > 1. || q.y > 1. || q.z > 1.) return 1.;
	float t = 1. / 3072., r = 0.;
	for(int i = -1; i <= 1; ++i) for(int j = -1; j <= 1; ++j) r += texture(shadow_map, vec3(q.xy + vec2(i, j) * t, q.z - .0006));
	return r / 9.;
}
vec3 lit(vec3 albedo, vec3 n, vec3 w) {
	float d = max(dot(n, sun_dir), 0.);
	vec3 irr = sun_col * d * (d > 0. ? shade(w, n) : 0.) + mix(hemi_down, hemi_up, .5 * n.y + .5);
	return albedo * irr / 3.14159;
}
vec3 whiten(vec3 c, vec3 n, vec3 w, float much) { return snow < .01 ? c : mix(c, vec3(.74, .78, .84), smoothstep(.2, .65, n.y) * clamp(snow * 1.35 * much - .35 * ns(w.xz * .09), 0., 1.)); }
// Light as it is when city_light turns it into a picture afterwards, otherwise the colours of the screen
vec4 shown(vec3 c) { return vec4(simple > .5 ? film(c, night) : c, 1.); }
vec4 finish(vec3 c, vec3 w) {
	float f = smoothstep(fog_near, fog_far, length(w - eye));
	c = mix(c, sky_low, f);
	return shown(c);
}
)";

// Street lamps. The map holds how well lit each spot is when every lamp burns.
char const* const lamp_fn = R"(
uniform sampler2D lamp_map; uniform float gas, electric, bulbs;
vec3 lamp_tone() { return mix(vec3(1., .56, .2), vec3(.84, .92, 1.), electric); }
vec3 street_light(vec3 w) { float l = texture(lamp_map, (w.xz + 3400.) / 6800.).r; return lamp_tone() * pow(l, mix(1., .7, electric)) * mix(.3 * gas, .62, electric) * night; }
)";

char const* const town_vs = R"(
layout(location = 0) in vec4 pos; layout(location = 1) in vec4 life; layout(location = 2) in vec4 nrm; layout(location = 3) in vec4 col; layout(location = 4) in vec4 info;
uniform mat4 vp, place;
out vec3 w, n, c, local, flat_n; out vec4 inf;
void main() {
	local = pos.xyz * .05; float up = alive(life); vec3 p = local; p.y *= up;
	if(up < .004) p = vec3(0., -900., 0.);
	w = (place * vec4(p, 1.)).xyz; flat_n = nrm.xyz; n = mat3(place) * nrm.xyz; c = col.rgb; inf = info;
	float hurt = ruin(w.xz);
	if(hurt > 0. && up >= .004) {
		float left = fract(sin(dot(floor(w.xz * 2. + .5), vec2(12.9898, 78.233))) * 43758.5453);
		w.y = mix(w.y, min(w.y, .7 + 6. * left * left), hurt); c = mix(c, vec3(.045, .04, .035) * (.6 + left), .78 * hurt); inf.y *= step(hurt, .4);
	}
	gl_Position = vp * vec4(w, 1.);
}
)";
char const* const town_fs = R"(
in vec3 w, n, c, local, flat_n; in vec4 inf; out vec4 o;
float hs(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float bx(vec2 f, vec2 a, vec2 b, vec2 s) { vec2 q = clamp((f - a) / s + .5, 0., 1.) * clamp((b - f) / s + .5, 0., 1.); return q.x * q.y; }
uniform float built;
// What roofs are laid with, told from their colour: tiles are red, slate is grey, copper is green and the rest is thatch or shingles
vec3 roofed(vec3 c, vec3 q, vec3 at, inout vec3 m) {
	float worn = ns(at.xz * .35); vec2 aside = normalize(vec2(q.z, -q.x) + 1e-5); vec3 flat_top = c * (.9 + .18 * ns(at.xz * .7)), bare = c;
	float along = dot(at.xz, aside), down = at.y / sqrt(max(1. - q.y * q.y, .01));
	float round_ = smoothstep(.05, .3, length(fwidth(aside)) * length(at.xz) / max(length(fwidth(at)), 1e-5)); // domes and spires, where single tiles would fan out
	float tile = smoothstep(1.7, 2.2, c.r / max(c.g, .001)), copper = step(c.r * 1.15, c.g), slate = (1. - tile) * (1. - copper) * step(c.r, c.b * 1.5), thatch = (1. - tile) * (1. - copper) * (1. - slate);
	vec2 size = tile > .5 ? vec2(.3, .42) : vec2(.4, .3), g = vec2(along, down) / size; float row = floor(g.y); g.x += tile > .5 ? 0. : .5 * mod(row, 2.); vec2 s = fwidth(vec2(along, down) / size);
	float near = 1. - smoothstep(.25, .7, max(s.x * .5, s.y)), one = mix(hs(vec2(floor(g.x), row)), .5, round_);
	m = normalize(m + vec3(aside.x, 0., aside.y) * (q.y < .35 || q.y > .97 ? 0. : .5 * cos(6.2832 * g.x) * near * tile * (1. - round_))); // each tile is a small arch
	float laid = (.74 + .34 * smoothstep(0., .55, fract(g.y))) * mix(.96 + .08 * one, .88 + .24 * one, tile);
	c *= mix(1., mix(1., laid, mix(.7, 1., tile)), near * (tile + slate));
	float seam = abs(fract(along / .8) - .5), sharp = fwidth(along / .8);
	c *= 1. - .3 * copper * smoothstep(.42 - sharp, .46, seam) * (1. - round_) * (1. - smoothstep(.2, .6, sharp));
	c *= 1. - thatch * (1. - round_) * .22 * ns(vec2(along * 7., down * .8)) * (1. - smoothstep(.1, .5, fwidth(along * 7.)));
	c *= .92 + .16 * ns(at.xz * .3 + at.y * .2);
	c = mix(c, vec3(.15, .15, .075), .14 * smoothstep(.55, .9, worn));
	return q.y < .35 ? bare : q.y > .97 ? flat_top : c;
}
// Plaster that has seen some winters, with a cornice under the eaves and a dark foot against the street
vec3 walled(vec3 c, float along, float up, vec4 what) {
	c *= .88 + .17 * ns(vec2(along * .8, up * .25)) + .07 * ns(vec2(along, up) * 3.);
	if(what.y < .5 || what.y > 1.5) return c;
	float top = what.w * .5, e = max(fwidth(up), .02), storey = max(2., floor(what.x + .5) * .1);
	c *= 1. - .38 * smoothstep(top - .55, top - .1, up); // under the edge of the roof
	if(what.w < 13.) return c;
	float from = up - storey * max(1., floor(up / storey + .5)), fine = 1. - smoothstep(.08, .3, e); // a band between the floors, with its shadow
	c = mix(c, c * 1.18 + .025, fine * smoothstep(-.1 - e, -.1 + e, from) * (1. - smoothstep(.1 - e, .1 + e, from)));
	c *= 1. - .35 * fine * smoothstep(-.28 - e, -.12, from) * (1. - smoothstep(-.12, -.1 + e, from));
	float ledge = smoothstep(top - 1. - e, top - .95 + e, up);
	c = mix(c, c * 1.25 + .04, ledge * .8) * (1. - .42 * smoothstep(top - 1.25 - e, top - 1.05, up) * (1. - ledge));
	return mix(c, c * .4, (1. - smoothstep(.7, .78 + e, up)) * .75);
}
void main() {
	vec3 m = normalize(n), q0 = normalize(flat_n), col = c; float glow = 0., glass = 0.;
	if(built > .5) col = roofed(col, q0, local, m);
	if(abs(q0.y) < .35) {
		if(built > .5) col = walled(col, dot(local.xz, normalize(vec2(q0.z, -q0.x) + 1e-5)), local.y, inf);
		col *= mix(.66, 1., smoothstep(0., 7., local.y)); float st = floor(inf.y + .5);
		if(st > .5) {
			float sp = st < 1.5 ? 2.3 : 4.2, sh = max(2., floor(inf.x + .5) * .1);
			vec2 g = vec2(dot(local.xz, normalize(vec2(q0.z, -q0.x) + 1e-5)) / sp, local.y / sh), f = fract(g), s = max(fwidth(g), vec2(1e-4)), id = floor(g);
			float on = step((id.y + .86) * sh, inf.w * .5), k = 1. - smoothstep(.3, .75, max(s.x, s.y));
			vec2 a = st < 1.5 ? vec2(.28, .27) : vec2(.15, .25), b = st < 1.5 ? vec2(.72, .84) : vec2(.85, .82);
			float fr = bx(f, a, b, s), pn, deep = 0., shut = 0.; vec2 v = f;
			if(built > .5) { // the window sits a hand inside the wall: look past the edge of the hole, and let the edge throw its shadow
				vec3 side = normalize(vec3(q0.z, 0., -q0.x) + 1e-5), to = normalize(eye - w); float into = (st < 1.5 ? .2 : .32), sun = dot(sun_dir, q0);
				v = f - vec2(dot(to, side), to.y) / max(dot(to, q0), .2) * into / vec2(sp, sh); deep = 1. - bx(v, a, b, s);
				if(sun > .02) shut = 1. - bx(v + vec2(dot(sun_dir, side), sun_dir.y) / sun * into / vec2(sp, sh), a, b, s);
			}
			pn = bx(v, a + vec2(.045, .035), b - vec2(.045, .035), s); vec3 wall = col;
			pn *= 1. - bx(v, vec2(.475, 0.), vec2(.525, 1.), s); pn *= 1. - bx(v, vec2(0., .61), vec2(1., .65), s);
			if(st < 1.5 && built > .5) { // a sill under each window, its shadow, and now and then a door
				float pick = hs(vec2(id.x * 3.7, floor(inf.z + .5) + 11.)), door = step(.84, pick) * step(id.y, .5) * step(0., local.y);
				col = mix(col, col * .55, on * k * (1. - door) * bx(f, vec2(a.x - .03, a.y - .07), vec2(b.x + .03, a.y - .01), s));
				col = mix(col, vec3(.62, .58, .5), on * k * (1. - door) * bx(f, vec2(a.x - .05, a.y - .035), vec2(b.x + .05, a.y), s));
				col = mix(col, mix(vec3(.05, .09, .06), vec3(.13, .055, .03), step(.92, pick)), on * k * door * bx(f, vec2(a.x, 0.), b, s)); fr *= 1. - door; pn *= (1. - door) * fr;
			}
			glass = on * mix((b.x - a.x) * (b.y - a.y) * .25, pn, k);
			float h = hs(id + floor(inf.z + .5)), area = (b.x - a.x) * (b.y - a.y); vec3 gl = mix(vec3(.045, .055, .065), vec3(.15, .18, .2), h * h);
			col = mix(col, mix(mix(vec3(.72, .69, .62), gl, pn) * (1. - .5 * shut), wall * .55, deep), fr * on * k); glass *= 1. - .7 * shut * k; col = mix(col, mix(col, gl, area * .55), on * (1. - k));
			float dark = mix(mix(.76, .6, gas), .5, bulbs); // share of the windows without a light
			glow = on * mix(area * .6 * (1. - dark), pn * step(dark, h) * (.5 + .5 * fract(h * 7.)), k);
		}
	}
	if(!gl_FrontFacing) m = -m;
	col = whiten(col, m, w, 1.);
	vec3 look = normalize(w - eye), back = reflect(look, m); float face = .05 + .8 * pow(1. - max(-dot(look, m), 0.), 4.);
	vec3 mirrored = glass * (1. - .5 * night) * (mix(sky_low, sky_top, clamp(back.y * 1.4, 0., 1.)) * face + sun_col / 3. * pow(max(dot(back, sun_dir), 0.), 40.) * 2.2);
	vec3 window = mix(mix(vec3(.62, .3, .08), vec3(1., .58, .2), gas), vec3(1.45, 1.1, .68), bulbs);
	vec3 below = street_light(w) * (1. - smoothstep(1.5, mix(6., 10., electric), w.y));
	o = finish(lit(col, m, w) + window * glow * night * 1.5 + mirrored + col * below, w);
}
)";
char const* const tree_vs = R"(
layout(location = 0) in vec3 pos; layout(location = 1) in vec4 nrm; layout(location = 2) in vec4 where; layout(location = 3) in vec3 life;
uniform mat4 vp; out vec3 w, n, c;
void main() {
	float up = alive(vec4(life, 0.)); vec3 p = vec3(pos.x * where.w * .1, pos.y * where.z * .1 * up, pos.z * where.w * .1);
	if(up < .004) p.y = -900.;
	w = p + vec3(where.x / 8., life.z > 1.5 ? 8.4 * walls : 0., -where.y / 8.); n = nrm.xyz;
	float k = fract(sin(where.x * 12.9 + where.y * 7.1) * 437.5); c = mix(vec3(.155, .235, .075), vec3(.28, .36, .12), k) * nrm.w; gl_Position = vp * vec4(w, 1.);
}
)";
char const* const plain_fs = R"(
in vec3 w, n, c; out vec4 o;
uniform float cover;
void main() { vec3 m = normalize(n); o = finish(lit(whiten(c, m, w, cover), m, w), w); }
)";
char const* const earth_vs = R"(
layout(location = 0) in vec3 pos; layout(location = 1) in vec3 nrm;
uniform mat4 vp; uniform float rise; out vec3 w, n, c;
void main() { w = vec3(pos.x, pos.y * rise, pos.z); n = nrm; c = mix(vec3(.19, .26, .095), vec3(.29, .35, .13), clamp(pos.y / 8., 0., 1.)); gl_Position = vp * vec4(w, 1.); }
)";
char const* const ground_vs = R"(
layout(location = 0) in vec2 pos; uniform mat4 vp; uniform float extent; out vec3 w;
void main() { w = vec3(pos.x * extent, 0., pos.y * extent); gl_Position = vp * vec4(w, 1.); }
)";
char const* const ground_fs = R"(
in vec3 w; out vec4 o; uniform sampler2D land, town, mask, outer, zone; uniform int wide;
// Cobbles seen from nearby, where the ground is grey enough to be stone, and broad stains that break up the even colour
vec3 trodden(vec3 c, vec2 p, float paved, float far) {
	float stone = paved * (1. - smoothstep(.5, .62, (c.r - c.b) / max(c.r, .001))) * step(c.g, c.r) * step(c.b, c.r) * (1. - smoothstep(120., 420., far));
	vec2 g = p / .55; g.x += .5 * mod(floor(g.y), 2.); vec2 e = abs(fract(g) - .5); float soft = 1. - smoothstep(.2, .7, max(fwidth(g.y), fwidth(p.x / .55)));
	c *= mix(1., (.82 + .28 * hh(floor(g))) * (1. - .35 * smoothstep(.38, .5, max(e.x, e.y))), stone * soft);
	return c * (.9 + .12 * ns(p * .06) + .08 * ns(p * 1.9));
}
void main() {
	vec3 c; float paved = 0.;
	if(wide == 1) { if(max(abs(w.x), abs(w.z)) < 3399.5) discard; c = texture(outer, clamp((w.xz + 10000.) / 20000., .002, .998)).rgb; }
	else {
		vec2 q = (w.xz + 3400.) / 6800.; c = texture(land, q).rgb; vec3 k = texture(mask, q).rgb; float yr = 1740. + k.r * 255.;
		float t = smoothstep(-2., 2., year - yr) * step(yr, 1990.) * (1. - smoothstep(.15, .6, k.g * walls));
		vec4 zn = texture(zone, q); float rising = dot(zn, zones * (1. - zones)) * 4.;
		t = max(t, smoothstep(.45, .55, dot(zn, zones) + (ns(w.xz * .02) - .5) * rising * .8));
		vec3 tw = texture(town, q).rgb; tw *= .9 + .2 * ns(w.xz * .8); c *= .92 + .16 * ns(w.xz * .35);
		c = mix(c, tw, t); paved = t; c *= 1. - .55 * ruin(w.xz) * t * (.7 + .6 * ns(w.xz * .15)); c = mix(c, vec3(.1, .2, .19), smoothstep(.3, .7, k.b) * smoothstep(.3, .9, walls));
	}
	float wet = smoothstep(.03, .085, c.b - c.r); vec3 add = vec3(0.); if(wide == 0) c = mix(trodden(c, w.xz, paved, distance(w, eye)), c, wet);
	if(wet > .01) {
		vec2 p = w.xz; float fade = 1. - smoothstep(600., 3500., length(w - eye));
		vec3 n = normalize(vec3((ns(p * .16 + time * .5) - ns(p * .16 + vec2(4.1, 0.) + time * .4)) * .22 * fade + .0001, 1., (ns(p.yx * .19 - time * .45) - ns(p.yx * .19 + vec2(3.3, 0.) - time * .5)) * .22 * fade));
		vec3 v = normalize(eye - w), r = reflect(-v, n); float fr = .04 + .8 * pow(1. - max(v.y, 0.), 4.);
		add = wet * (mix(sky_low, sky_top, clamp(r.y * 1.4, 0., 1.)) * fr + sun_col / 3. * min(pow(max(dot(r, sun_dir), 0.), 160.) * .9, .55) * fade); c = mix(c, c * (1. - fr), wet);
	}
	c = mix(whiten(c, vec3(0., 1., 0.), w, 1. - .5 * paved * (1. - smoothstep(.0, .05, c.g - c.r))), c, wet);
	o = finish(lit(c, vec3(0., 1., 0.), w) + add + c * street_light(w) * paved * (1. - wet) * (1. - ruin(w.xz)), w);
}
)";
char const* const sky_vs = R"(
uniform mat4 inv; out vec3 d;
void main() { vec2 p = vec2(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1.); vec4 a = inv * vec4(p, 1., 1.); d = a.xyz / a.w - eye_pos; gl_Position = vec4(p, .99999, 1.); }
)";
char const* const sky_fs = R"(
in vec3 d; out vec4 o;
void main() {
	vec3 v = normalize(d); float h = max(v.y, 0.); vec3 c = mix(sky_low, sky_top, pow(smoothstep(0., .42, h), .7)); float s = max(dot(v, sun_dir), 0.); vec3 sc = sun_col / 3.;
	c += sc * (pow(s, 900.) * 3. * (1. - night) + pow(s, 9.) * .22);
	vec2 p = v.xz / (h + .16) * 1.5 + time * .004; float n = ns(p) * .5 + ns(p * 2.3) * .28 + ns(p * 5.1) * .15 + ns(p * 11.) * .07; float cl = smoothstep(.5, .78, n) * smoothstep(.01, .12, h);
	c = mix(c, mix(sky_low * 1.08 + sc * .12, vec3(.1, .12, .2), night * .8), cl * .62); c += step(.9975, hh(floor(v.xz / (h + .3) * 220.))) * night * smoothstep(.1, .4, h) * .7;
	o = shown(c);
}
)";
char const* const smoke_vs = R"(
layout(location = 0) in vec4 from; layout(location = 1) in vec3 kind;
uniform mat4 vp; uniform float time; uniform vec3 cam_right, cam_up; out vec2 uv; out vec3 w; out vec3 tone; flat out int what;
void main() {
	vec2 q = vec2(gl_VertexID == 1 || gl_VertexID == 2 || gl_VertexID == 4 ? 1. : -1., gl_VertexID == 2 || gl_VertexID == 4 || gl_VertexID == 5 ? 1. : -1.); uv = q; what = int(kind.x + .5);
	float i = float(gl_InstanceID % 16), pace = what == 2 ? .55 : what == 3 ? .22 : .05, a = fract(kind.y * 7.13 + i * .618), t = fract(a + time * pace * (.85 + .3 * fract(a * 9.))), r, o; vec3 p;
	if(what == 2) { p = vec3(sin(a * 40.) * 2.6, t * 8., cos(a * 53.) * 2.6) * from.w; r = (2.6 - 2. * t) * from.w; o = smoothstep(0., .15, t) * (1. - t); }
	else if(what == 3) { p = vec3(t * 9., 1.5 + t * 4., sin(a * 30.) * 2.) * from.w; r = (1. + 6. * t) * from.w; o = step(i, 2.) * (1. - t) * (1. - t) * smoothstep(0., .04, t) * 1.3; }
	else { p = vec3(t * 62. + sin(a * 40.) * 5. * t, 50. * t * (1.4 - t * .6), -t * 24. + cos(a * 50.) * 5. * t) * from.w; r = (1.5 + 13. * t) * from.w; o = smoothstep(0., .06, t) * (1. - t) * (1. - t); }
	o *= kind.z; w = from.xyz + p; w += (cam_right * q.x + cam_up * q.y) * r; tone = vec3(o, t, a); gl_Position = o < .003 ? vec4(2., 2., 2., 1.) : vp * vec4(w, 1.);
}
)";
char const* const smoke_fs = R"(
in vec2 uv; in vec3 w; in vec3 tone; flat in int what; out vec4 o;
void main() {
	float d = length(uv), k = smoothstep(1., .15, d + (ns(uv * 2.3 + tone.z * 90.) - .5) * .5); if(k * tone.x < .004) discard;
	if(what == 2) { o = shown(mix(vec3(1., .27, .02), vec3(1., .71, .17), k * (1. - tone.y)) * 1.8); o.a = k * tone.x; return; }
	vec3 c = what == 1 ? mix(vec3(.035, .032, .03), sky_low * .7, .18 + .4 * tone.y) : mix(vec3(.3, .29, .28), sky_low, .5 + .4 * tone.y); c *= 1. - night * .6; o = finish(c, w); o.a = k * tone.x * (what == 1 ? .8 : .62);
}
)";
// A post with a lantern on top, low for gas and tall for electric light
char const* const lamp_vs = R"(
layout(location = 0) in vec3 pos; layout(location = 1) in vec4 nrm; layout(location = 2) in vec2 where; layout(location = 3) in vec4 life;
uniform mat4 vp; uniform vec3 eye; uniform float gas, electric; out vec3 w, n; out float top;
void main() {
	vec3 foot = vec3(where.x, 0., -where.y); float up = alive(life) * gas * (1. - smoothstep(.15, .5, ruin(foot.xz))); w = foot + vec3(pos.x, pos.y * mix(3.6, 6.4, electric) * up, pos.z); n = nrm.xyz; top = nrm.w;
	gl_Position = up < .01 || distance(foot, eye) > 900. ? vec4(2., 2., 2., 1.) : vp * vec4(w, 1.);
}
)";
char const* const lamp_fs = R"(
in vec3 w, n; in float top; out vec4 o;
void main() { o = finish(lit(mix(vec3(.02, .026, .022), vec3(.5, .52, .5), top), normalize(n), w) + lamp_tone() * top * night * 1.5, w); }
)";
// The light itself, never smaller than a few pixels so that the streets can be followed from afar
char const* const glow_vs = R"(
layout(location = 2) in vec2 where; layout(location = 3) in vec4 life;
uniform mat4 vp; uniform vec3 eye, cam_right, cam_up; uniform float gas, electric, time; out vec2 uv; out vec3 w; out float power;
void main() {
	uv = vec2(gl_VertexID == 1 || gl_VertexID == 2 || gl_VertexID == 4 ? 1. : -1., gl_VertexID == 2 || gl_VertexID == 4 || gl_VertexID == 5 ? 1. : -1.);
	float up = alive(life) * gas * (1. - smoothstep(.15, .5, ruin(vec2(where.x, -where.y)))); w = vec3(where.x, mix(3.4, 6.1, electric) * up, -where.y); float far = distance(w, eye), least = far * .0024, r = max(mix(1.1, 1.7, electric), least);
	float flicker = 1. - .12 * (1. - electric) * (.5 + .5 * sin(time * 5. + where.x * 3.1 + where.y * 1.7));
	power = up * flicker * mix(1., .55, smoothstep(600., 3500., far)); w += normalize(eye - w) * .7 + (cam_right * uv.x + cam_up * uv.y) * r;
	gl_Position = power < .01 ? vec4(2., 2., 2., 1.) : vp * vec4(w, 1.);
}
)";
char const* const glow_fs = R"(
in vec2 uv; in vec3 w; in float power; out vec4 o;
void main() { float d = length(uv), k = exp(-d * d * 14.) * 1.1 + .22 * pow(max(1. - d, 0.), 2.); o = vec4(lamp_tone() * k * power * min(night * 1.4, 1.) * (1. - smoothstep(fog_near, fog_far, distance(w, eye))), 1.); }
)";
char const* const none_fs = "void main() { }\n";

glm::vec3 hex(uint32_t v) {
	auto f = [](uint32_t c) { float x = float(c & 255) / 255.f; return x < .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f); };
	return glm::vec3(f(v >> 16), f(v >> 8), f(v));
}
void u1(GLuint p, char const* n, float v) { glUniform1f(glGetUniformLocation(p, n), v); }
void u3(GLuint p, char const* n, glm::vec3 v) { glUniform3fv(glGetUniformLocation(p, n), 1, glm::value_ptr(v)); }
void um(GLuint p, char const* n, glm::mat4 const& m) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, glm::value_ptr(m)); }
void ui(GLuint p, char const* n, int32_t v) { glUniform1i(glGetUniformLocation(p, n), v); }
void set_scars(GLuint p, look const& l) {
	glm::vec4 s[most_scars]; int32_t n = 0;
	for(auto const& q : l.scars) if(q.w > 0.f && q.z > 0.f) s[n++] = glm::vec4(q.x, -q.y, q.z, q.w);
	if(n) glUniform4fv(glGetUniformLocation(p, "scars"), n, glm::value_ptr(s[0]));
	ui(p, "scar_count", n);
}
} // namespace

void renderer::box::add(glm::vec3 p) {
	low = glm::min(low, p);
	high = glm::max(high, p);
}

bool renderer::box::in_view(glm::mat4 const& vp) const {
	if(low.x > high.x)
		return false;
	int32_t out[6] = {0, 0, 0, 0, 0, 0}; // corners beyond each side of the picture
	for(int32_t i = 0; i < 8; ++i) {
		auto p = vp * glm::vec4(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z, 1.f);
		for(int32_t k = 0; k < 3; ++k) {
			out[2 * k] += p[k] < -p.w;
			out[2 * k + 1] += p[k] > p.w;
		}
	}
	return std::none_of(std::begin(out), std::end(out), [](int32_t n) { return n == 8; });
}

GLuint renderer::program(char const* vs, char const* fs) {
	auto one = [&](GLenum kind, std::string const& src) {
		auto s = glCreateShader(kind); auto t = src.c_str(); glShaderSource(s, 1, &t, nullptr); glCompileShader(s);
		GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
		if(!ok) { char log[2048]; glGetShaderInfoLog(s, 2048, nullptr, log); message += log; }
		return s;
	};
	bool lights = fs != none_fs;
	std::string v = std::string(head) + (vs == sky_vs ? "uniform vec3 eye_pos;\n" : std::string(life_fn) + (vs == town_vs || vs == lamp_vs || vs == glow_vs ? scar_fn : "")) + vs;
	std::string f = std::string(head) + (fs == ground_fs ? "uniform float year, walls; uniform vec4 zones;\n" + std::string(scar_fn) : "") + (lights ? std::string(film_fn) + light_fn : "") + (lights && fs != plain_fs && fs != sky_fs && fs != smoke_fs ? lamp_fn : "") + fs;
	auto a = one(GL_VERTEX_SHADER, v), b = one(GL_FRAGMENT_SHADER, f); auto p = glCreateProgram(); glAttachShader(p, a); glAttachShader(p, b); glLinkProgram(p);
	GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if(!ok) { char log[2048]; glGetProgramInfoLog(p, 2048, nullptr, log); message += log; }
	glDeleteShader(a); glDeleteShader(b);
	return p;
}

GLuint renderer::make_texture(picture p, bool srgb) {
	GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, p.w, p.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, p.rgba); glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, srgb ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); if(srgb) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.f);
	return t;
}

void renderer::make_trees(int16_t const* t, size_t n) {
	// sorted into squares, so that those outside the picture can be left out
	constexpr int32_t across = 8; auto square = [&](size_t i) { auto k = [](int16_t v) { return std::clamp(int32_t((float(v) / 8.f + half_size) / (2.f * half_size) * float(across)), 0, across - 1); }; return k(t[7 * i + 1]) * across + k(t[7 * i]); };
	std::vector<std::vector<int16_t>> sorted(size_t(across * across)); for(size_t i = 0; i < n; ++i) { auto& s = sorted[size_t(square(i))]; s.insert(s.end(), t + 7 * i, t + 7 * i + 7); }
	std::vector<int16_t> all; all.reserve(n * 7); groves.clear();
	for(auto const& s : sorted) { if(s.empty()) continue; grove g{{}, GLuint(all.size() / 7), GLsizei(s.size() / 7)}; for(size_t i = 0; i < s.size(); i += 7) { float r = float(s[i + 3]) * .1f; glm::vec3 p(float(s[i]) / 8.f, 0.f, -float(s[i + 1]) / 8.f); g.room.add(p - glm::vec3(r, 0.f, r)); g.room.add(p + glm::vec3(r, float(s[i + 2]) * .1f + 9.f, r)); } all.insert(all.end(), s.begin(), s.end()); groves.push_back(g); }
	// a ball of leaves made from a twice-split octahedron, on a four-sided trunk
	std::vector<float> v; auto push = [&](glm::vec3 p, glm::vec3 nr, float k) { for(float f : {p.x, p.y, p.z, nr.x, nr.y, nr.z, k}) v.push_back(f); };
	auto crown = [&](glm::vec3 a) { a = glm::normalize(a); push(glm::vec3(a.x, .64f + a.y * .36f, a.z), a, .62f + .38f * (a.y + 1.f) * .5f); };
	auto split = [&](auto&& self, glm::vec3 a, glm::vec3 b, glm::vec3 c, int d) -> void {
		if(d == 0) { crown(a); crown(b); crown(c); return; }
		auto ab = glm::normalize(a + b), bc = glm::normalize(b + c), ca = glm::normalize(c + a); self(self, a, ab, ca, d - 1); self(self, ab, b, bc, d - 1); self(self, ca, bc, c, d - 1); self(self, ab, bc, ca, d - 1);
	};
	for(float y : {1.f, -1.f}) for(int i = 0; i < 4; ++i) { float a = float(i) * 1.5707963f, b = a + 1.5707963f; split(split, {std::cos(a), 0.f, std::sin(a)}, {0.f, y, 0.f}, {std::cos(b), 0.f, std::sin(b)}, 1); }
	for(int i = 0; i < 4; ++i) { float a = float(i) * 1.5707963f, b = a + 1.5707963f; glm::vec3 p(std::cos(a) * .12f, 0.f, std::sin(a) * .12f), q(std::cos(b) * .12f, 0.f, std::sin(b) * .12f), up(0.f, .4f, 0.f), m = glm::normalize(p + q); push(p, m, .45f); push(q, m, .45f); push(q + up, m, .45f); push(p, m, .45f); push(q + up, m, .45f); push(p + up, m, .45f); }
	tree_verts = GLsizei(v.size() / 7); tree_count = GLsizei(n); glGenVertexArrays(1, &tree_vao); glBindVertexArray(tree_vao);
	glGenBuffers(1, &tree_vbo); glBindBuffer(GL_ARRAY_BUFFER, tree_vbo); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * 4), v.data(), GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(12));
	glGenBuffers(1, &tree_inst); glBindBuffer(GL_ARRAY_BUFFER, tree_inst); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(n * 14), all.data(), GL_STATIC_DRAW);
	glVertexAttribPointer(2, 4, GL_SHORT, GL_FALSE, 14, nullptr); glVertexAttribPointer(3, 3, GL_SHORT, GL_FALSE, 14, reinterpret_cast<void*>(8)); glVertexAttribDivisor(2, 1); glVertexAttribDivisor(3, 1);
	for(GLuint i = 0; i < 4; ++i) glEnableVertexAttribArray(i);
}

void renderer::make_lamps(std::vector<glm::vec2> const& lamps, picture mask, picture zone) {
	struct stand { float x, y; int16_t life[4]; }; // life as for the houses
	std::vector<stand> stands;
	auto under = [](picture p, glm::vec2 at) { // the pixel of a picture of the ground
		auto k = [](float v, int32_t n) { return std::clamp(int32_t(v / (2.f * half_size) * float(n)), 0, n - 1); };
		return p.rgba + (size_t(k(half_size - at.y, p.h)) * size_t(p.w) + size_t(k(half_size + at.x, p.w))) * 4;
	};
	for(auto q : lamps) {
		auto m = under(mask, q), z = under(zone, q);
		if(m[0] < 250)
			stands.push_back({q.x, q.y, {int16_t(1740 + m[0]), 9999, int16_t(m[1] > 127 ? 1 : 0), 0}});
		else if(auto most = std::max_element(z, z + 4); *most > 127)
			stands.push_back({q.x, q.y, {1700, 9999, 0, int16_t(most - z + 1)}});
	}
	lamp_count = GLsizei(stands.size());

	// how well lit the ground is
	constexpr int32_t n = 2048, reach = 6;
	constexpr float wide = 2.f * half_size / float(n);
	std::vector<uint8_t> light(size_t(n) * size_t(n), 0);
	for(auto const& s : stands) {
		float px = (half_size + s.x) / wide - .5f, py = (half_size - s.y) / wide - .5f;
		for(int32_t y = std::max(0, int32_t(py) - reach); y <= std::min(n - 1, int32_t(py) + reach); ++y)
			for(int32_t x = std::max(0, int32_t(px) - reach); x <= std::min(n - 1, int32_t(px) + reach); ++x) {
				float d = glm::length(glm::vec2(float(x) - px, float(y) - py)) * wide, k = std::max(0.f, 1.f - d / 19.f);
				auto& l = light[size_t(y) * size_t(n) + size_t(x)];
				l = uint8_t(std::min(255.f, float(l) + 235.f * k * k));
			}
	}
	glGenTextures(1, &lamp_map); glBindTexture(GL_TEXTURE_2D, lamp_map); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, n, n, 0, GL_RED, GL_UNSIGNED_BYTE, light.data()); glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	std::vector<float> v; // position with the height as a share of the whole, normal, and 1 for the lantern
	auto side = [&](float r0, float y0, float r1, float y1, float top) {
		for(int32_t i = 0; i < 4; ++i) {
			float a = float(i) * 1.5707963f, b = a + 1.5707963f, m = a + .7853982f;
			glm::vec3 p[4] = {{std::cos(a) * r0, y0, std::sin(a) * r0}, {std::cos(b) * r0, y0, std::sin(b) * r0}, {std::cos(b) * r1, y1, std::sin(b) * r1}, {std::cos(a) * r1, y1, std::sin(a) * r1}};
			for(int32_t k : {0, 1, 2, 0, 2, 3})
				for(float f : {p[k].x, p[k].y, p[k].z, std::cos(m), 0.f, std::sin(m), top})
					v.push_back(f);
		}
	};
	side(.13f, 0.f, .07f, .86f, 0.f);
	side(.14f, .86f, .3f, .97f, 1.f);
	side(.34f, .97f, .03f, 1.04f, 0.f);
	lamp_verts = GLsizei(v.size() / 7);
	glGenBuffers(1, &lamp_inst); glBindBuffer(GL_ARRAY_BUFFER, lamp_inst); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(stands.size() * sizeof(stand)), stands.data(), GL_STATIC_DRAW);
	for(GLuint* a : {&lamp_vao, &glow_vao}) {
		glGenVertexArrays(1, a); glBindVertexArray(*a);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(stand), nullptr); glVertexAttribPointer(3, 4, GL_SHORT, GL_FALSE, sizeof(stand), reinterpret_cast<void*>(8));
		for(GLuint i : {2u, 3u}) { glEnableVertexAttribArray(i); glVertexAttribDivisor(i, 1); }
	}
	glBindVertexArray(lamp_vao); glGenBuffers(1, &lamp_vbo); glBindBuffer(GL_ARRAY_BUFFER, lamp_vbo); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * 4), v.data(), GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(12)); glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
}

void renderer::make_earth(earthwork& e, int16_t const* s, size_t nv, uint32_t const* ix, size_t ni) {
	std::vector<glm::vec3> p(nv), n(nv, glm::vec3(0.f));
	for(size_t i = 0; i < nv; ++i) p[i] = glm::vec3(float(s[3 * i]) / 8.f, float(s[3 * i + 2]) / 100.f - .05f, -float(s[3 * i + 1]) / 8.f);
	for(size_t i = 0; i + 2 < ni; i += 3) { auto f = glm::cross(p[ix[i + 1]] - p[ix[i]], p[ix[i + 2]] - p[ix[i]]); for(int k = 0; k < 3; ++k) n[ix[i + size_t(k)]] += f; }
	std::vector<glm::vec3> v; v.reserve(nv * 2); for(size_t i = 0; i < nv; ++i) { auto m = glm::normalize(n[i] + glm::vec3(0.f, 1e-5f, 0.f)); v.push_back(p[i]); v.push_back(m.y < 0.f ? -m : m); }
	glGenVertexArrays(1, &e.vao); glBindVertexArray(e.vao); glGenBuffers(1, &e.vbo); glBindBuffer(GL_ARRAY_BUFFER, e.vbo); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * 12), v.data(), GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, nullptr); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12)); glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
	glGenBuffers(1, &e.ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, e.ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(ni * 4), ix, GL_STATIC_DRAW); e.count = GLsizei(ni);
}

bool renderer::load(char const* data, size_t size, picture land, picture town, picture mask, picture far_land, picture zone, std::vector<glm::vec2> const& lamps) {
	unload(); uint32_t hd[3];
	if(size < 16 || std::memcmp(data, "CITY", 4) != 0) { message = "not a town file"; return false; }
	std::memcpy(hd, data + 4, 12); if(hd[0] != 1 || hd[1] > 4096 || hd[2] != 7) { message = "unknown town file version"; return false; }
	size_t at = 16, need = at + size_t(hd[1]) * sizeof(part) + 7 * 4; if(size < need) { message = "town file is cut short"; return false; }
	parts.resize(hd[1]); std::memcpy(parts.data(), data + at, hd[1] * sizeof(part)); at += hd[1] * sizeof(part);
	uint32_t len[7]; std::memcpy(len, data + at, 28); at += 28; char const* blk[7]; for(int i = 0; i < 7; ++i) { if(len[i] > size - at) { message = "town file is cut short"; parts.clear(); return false; } blk[i] = data + at; at += len[i]; }
	for(auto const& p : parts) if((size_t(p.first) + p.count) * 4 > len[1]) { message = "town file is damaged"; parts.clear(); return false; }
	rooms.assign(parts.size(), box{});
	for(size_t i = 0; i < parts.size(); ++i) { // the corners of a part lie together, up to where the next part begins
		size_t end = len[0] / 28; for(auto const& o : parts) if(o.base > parts[i].base) end = std::min(end, size_t(o.base));
		for(size_t k = parts[i].base; k < end; ++k) { int16_t c[3]; std::memcpy(c, blk[0] + k * 28, 6); rooms[i].add(glm::vec3(parts[i].x + float(c[0]) * .05f, float(c[1]) * .05f, parts[i].z + float(c[2]) * .05f)); }
	}
	p_town = program(town_vs, town_fs); p_tree = program(tree_vs, plain_fs); p_earth = program(earth_vs, plain_fs); p_ground = program(ground_vs, ground_fs); p_sky = program(sky_vs, sky_fs); p_smoke = program(smoke_vs, smoke_fs); p_lamp = program(lamp_vs, lamp_fs); p_glow = program(glow_vs, glow_fs);
	p_town_s = program(town_vs, none_fs); p_tree_s = program(tree_vs, none_fs); p_earth_s = program(earth_vs, none_fs); if(!message.empty()) { unload(); return false; }
	glGenVertexArrays(1, &vao); glBindVertexArray(vao); glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, len[0], blk[0], GL_STATIC_DRAW);
	glVertexAttribPointer(0, 4, GL_SHORT, GL_FALSE, 28, nullptr); glVertexAttribPointer(1, 4, GL_SHORT, GL_FALSE, 28, reinterpret_cast<void*>(8)); glVertexAttribPointer(2, 4, GL_BYTE, GL_TRUE, 28, reinterpret_cast<void*>(16)); glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, 28, reinterpret_cast<void*>(20)); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_FALSE, 28, reinterpret_cast<void*>(24));
	for(GLuint i = 0; i < 5; ++i) glEnableVertexAttribArray(i);
	glGenBuffers(1, &ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, len[1], blk[1], GL_STATIC_DRAW);
	auto copy16 = [&](int i) { std::vector<int16_t> r(len[i] / 2); std::memcpy(r.data(), blk[i], r.size() * 2); return r; }; auto copy32 = [&](int i) { std::vector<uint32_t> r(len[i] / 4); std::memcpy(r.data(), blk[i], r.size() * 4); return r; };
	auto tr = copy16(2); make_trees(tr.data(), tr.size() / 7); { auto v = copy16(3); auto x = copy32(4); make_earth(west, v.data(), v.size() / 3, x.data(), x.size()); } { auto v = copy16(5); auto x = copy32(6); make_earth(east, v.data(), v.size() / 3, x.data(), x.size()); }
	float sq[] = {-1, -1, 1, 1, 1, -1, -1, -1, -1, 1, 1, 1}; GLuint sb; glGenVertexArrays(1, &sheet_vao); glBindVertexArray(sheet_vao); glGenBuffers(1, &sb); glBindBuffer(GL_ARRAY_BUFFER, sb); glBufferData(GL_ARRAY_BUFFER, sizeof(sq), sq, GL_STATIC_DRAW); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr); glEnableVertexAttribArray(0);
	glGenVertexArrays(1, &empty_vao); tex[0] = make_texture(land, true); tex[1] = make_texture(town, true); tex[2] = make_texture(mask, false); tex[3] = make_texture(far_land, true); tex[4] = make_texture(zone, false); make_lamps(lamps, mask, zone);
	glGenVertexArrays(1, &smoke_vao); glGenBuffers(1, &smoke_vbo); glBindVertexArray(smoke_vao); glBindBuffer(GL_ARRAY_BUFFER, smoke_vbo); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 28, nullptr); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(16)); for(GLuint i = 0; i < 2; ++i) { glEnableVertexAttribArray(i); glVertexAttribDivisor(i, 16); }
	glGenTextures(1, &shadow_tex); glBindTexture(GL_TEXTURE_2D, shadow_tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadow_size, shadow_size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	GLint old = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old); glGenFramebuffers(1, &shadow_fbo); glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadow_tex, 0); glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE); glBindFramebuffer(GL_FRAMEBUFFER, GLuint(old));
	glBindVertexArray(0); glBindTexture(GL_TEXTURE_2D, 0); first_frame = true; return true;
}

void renderer::unload() {
	for(auto& m : models) { glDeleteVertexArrays(1, &m.vao); glDeleteBuffers(1, &m.vbo); glDeleteBuffers(1, &m.ibo); }
	models.clear(); things.clear(); smoke.clear();
	for(GLuint* v : {&vao, &tree_vao, &west.vao, &east.vao, &sheet_vao, &empty_vao, &smoke_vao, &lamp_vao, &glow_vao}) if(*v) { glDeleteVertexArrays(1, v); *v = 0; }
	for(GLuint* b : {&vbo, &ibo, &tree_vbo, &tree_inst, &west.vbo, &west.ibo, &east.vbo, &east.ibo, &smoke_vbo, &lamp_vbo, &lamp_inst}) if(*b) { glDeleteBuffers(1, b); *b = 0; }
	for(GLuint* t : {&tex[0], &tex[1], &tex[2], &tex[3], &tex[4], &shadow_tex, &lamp_map}) if(*t) { glDeleteTextures(1, t); *t = 0; }
	for(GLuint* p : {&p_town, &p_tree, &p_earth, &p_ground, &p_sky, &p_smoke, &p_lamp, &p_glow, &p_town_s, &p_tree_s, &p_earth_s}) if(*p) { glDeleteProgram(*p); *p = 0; }
	if(shadow_fbo) { glDeleteFramebuffers(1, &shadow_fbo); shadow_fbo = 0; } parts.clear(); rooms.clear(); groves.clear(); dark.unload();
}

void renderer::common(GLuint p, glm::mat4 const& vp, look const& l) {
	glUseProgram(p); um(p, "vp", vp); um(p, "shadow_vp", shadow_vp); u1(p, "year", l.year); u1(p, "walls", l.walls); u1(p, "snow", l.snow); glUniform4fv(glGetUniformLocation(p, "zones"), 1, l.zones); u1(p, "time", l.time); u3(p, "sun_dir", sky.dir); u3(p, "sun_col", sky.sun * sky.sun_i); u3(p, "hemi_up", sky.up * sky.hemi_i); u3(p, "hemi_down", sky.down * sky.hemi_i); u3(p, "sky_top", sky.top); u3(p, "sky_low", sky.low); u3(p, "eye", eye); u1(p, "night", sky.night); u1(p, "fog_near", fog_near); u1(p, "fog_far", fog_far); ui(p, "shadow_map", 4); u1(p, "simple", straight ? 1.f : 0.f); ui(p, "lamp_map", 6); u1(p, "gas", l.gas); u1(p, "electric", l.electric); u1(p, "bulbs", l.bulbs);
}

void renderer::scene(glm::mat4 const& vp, look const& l, bool shadow) {
	auto p = shadow ? p_town_s : p_town; common(p, vp, l); set_scars(p, l); glBindVertexArray(vao); auto place = glGetUniformLocation(p, "place");
	u1(p, "built", 1.f);
	for(size_t i = 0; i < parts.size(); ++i) { auto const& q = parts[i]; if(!rooms[i].in_view(vp)) continue; glUniformMatrix4fv(place, 1, GL_FALSE, glm::value_ptr(glm::translate(glm::mat4(1.f), glm::vec3(q.x, 0.f, q.z)))); glDrawElementsBaseVertex(GL_TRIANGLES, GLsizei(q.count), GL_UNSIGNED_INT, reinterpret_cast<void*>(size_t(q.first) * 4), GLint(q.base)); }
	ui(p, "scar_count", 0); // what the game puts here stands whole
	glVertexAttrib4f(1, 0.f, 9999.f, 0.f, 0.f); int32_t bound = -1; u1(p, "built", 0.f); // sails and tents have no tiles
	for(auto const& t : things) {
		if(t.model < 0 || size_t(t.model) >= models.size() || models[size_t(t.model)].count == 0) continue;
		auto const& m = models[size_t(t.model)]; if(bound != t.model) { glBindVertexArray(m.vao); bound = t.model; }
		glUniformMatrix4fv(place, 1, GL_FALSE, glm::value_ptr(t.where)); glDrawElements(GL_TRIANGLES, m.count, GL_UNSIGNED_INT, nullptr);
	}
	p = shadow ? p_tree_s : p_tree; common(p, vp, l); u1(p, "cover", .55f); glBindVertexArray(tree_vao); for(auto const& g : groves) if(g.room.in_view(vp)) glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, tree_verts, g.count, g.first);
	p = shadow ? p_earth_s : p_earth; common(p, vp, l); u1(p, "cover", 1.f); u1(p, "rise", 1.f); glBindVertexArray(east.vao); glDrawElements(GL_TRIANGLES, east.count, GL_UNSIGNED_INT, nullptr);
	if(l.walls > .01f) { u1(p, "rise", l.walls); glBindVertexArray(west.vao); glDrawElements(GL_TRIANGLES, west.count, GL_UNSIGNED_INT, nullptr); }
}

void renderer::draw(int32_t width, int32_t height, camera const& c, look const& l, GLuint target) {
	if(!vao || width <= 0 || height <= 0) return;
	static const sky_state skies[4] = {
		{{.78f, .36f, .42f}, hex(0xffdcae), hex(0xcfdfee), hex(0xa98e66), hex(0x5b94c4), hex(0xe9dfca), 3.1f, 1.5f, 0.f}, {{.25f, .88f, .5f}, hex(0xfff3dd), hex(0xdbe8f3), hex(0xb39f7c), hex(0x4b87bd), hex(0xcfdde2), 3.f, 1.5f, 0.f},
		{{-.9f, .16f, -.1f}, hex(0xff9c52), hex(0xb9a9c4), hex(0x8b6a58), hex(0x4f5b8e), hex(0xf2ad76), 3.f, 1.05f, .55f}, {{-.45f, .55f, .5f}, hex(0x9db4e6), hex(0x5a6c9c), hex(0x2c2b38), hex(0x0b1330), hex(0x27345a), .75f, .62f, 1.f}};
	auto const& s = skies[std::clamp(l.hour, 0, 3)]; float k = first_frame ? 1.f : .06f; first_frame = false; sky.dir = glm::normalize(glm::mix(sky.dir, glm::normalize(s.dir), k));
	for(auto m : {&sky_state::sun, &sky_state::up, &sky_state::down, &sky_state::top, &sky_state::low}) sky.*m = glm::mix(sky.*m, s.*m, k); for(auto m : {&sky_state::sun_i, &sky_state::hemi_i, &sky_state::night}) sky.*m = glm::mix(sky.*m, s.*m, k);

	float h = std::max(6.f, std::sin(c.pitch) * c.distance), back = std::cos(c.pitch) * c.distance; glm::vec3 mid(c.x, std::min(14.f, h * .4f), -c.y); eye = glm::vec3(c.x - std::sin(c.heading) * back, h, -c.y + std::cos(c.heading) * back);
	float near_z = std::clamp(c.distance * .015f, .8f, 40.f); auto view = glm::lookAt(eye, mid, glm::vec3(0.f, 1.f, 0.f)); auto vp = glm::perspective(.733f, float(width) / float(height), near_z, 26000.f) * view; seen = vp; fog_near = std::clamp(c.distance * .9f, 700.f, 4500.f); fog_far = std::clamp(c.distance * 2.f + 6000.f, 6000.f, 14000.f);

	GLboolean had_depth = glIsEnabled(GL_DEPTH_TEST), had_cull = glIsEnabled(GL_CULL_FACE), had_blend = glIsEnabled(GL_BLEND); GLint func = 0, active = 0; glGetIntegerv(GL_DEPTH_FUNC, &func); glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
	glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE); glDepthRange(0., 1.); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
	GLuint screen = target, room = l.fine ? dark.open(width, height, screen) : 0; straight = room == 0; if(room) target = room;

	float r = std::clamp(c.distance * 1.15f, 260.f, 3000.f), px = 8.f * r / float(shadow_size); glm::vec3 look_at(c.x + std::sin(c.heading) * r * .25f, 0.f, -c.y - std::cos(c.heading) * r * .25f); look_at = glm::floor(look_at / px) * px;
	shadow_vp = glm::ortho(-r, r, -r, r, 200.f, 9000.f) * glm::lookAt(look_at + sky.dir * 4000.f, look_at, glm::vec3(0.f, 1.f, 0.f)); glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo); glViewport(0, 0, shadow_size, shadow_size); glClear(GL_DEPTH_BUFFER_BIT); scene(shadow_vp, l, true);

	glBindFramebuffer(GL_FRAMEBUFFER, target); glViewport(0, 0, width, height); glClear(GL_DEPTH_BUFFER_BIT); glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, shadow_tex); glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, lamp_map); scene(vp, l, false);
	bool lamps = l.gas > .01f && lamp_count > 0; if(lamps) { common(p_lamp, vp, l); set_scars(p_lamp, l); glBindVertexArray(lamp_vao); glDrawArraysInstanced(GL_TRIANGLES, 0, lamp_verts, lamp_count); }
	common(p_ground, vp, l); set_scars(p_ground, l); char const* names[] = {"land", "town", "mask", "outer"}; for(int i = 0; i < 4; ++i) { glActiveTexture(GLenum(GL_TEXTURE0 + i)); glBindTexture(GL_TEXTURE_2D, tex[i]); ui(p_ground, names[i], i); } glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, tex[4]); ui(p_ground, "zone", 5);
	glBindVertexArray(sheet_vao); u1(p_ground, "extent", half_size); ui(p_ground, "wide", 0); glDrawArrays(GL_TRIANGLES, 0, 6); u1(p_ground, "extent", 22000.f); ui(p_ground, "wide", 1); glDrawArrays(GL_TRIANGLES, 0, 6);
	common(p_sky, vp, l); um(p_sky, "inv", glm::inverse(vp)); u3(p_sky, "eye_pos", eye); glBindVertexArray(empty_vao); glDrawArrays(GL_TRIANGLES, 0, 3);

	bool glowing = lamps && sky.night > .01f;
	if(!smoke.empty() || glowing) {
		GLint sr = 0, dr = 0, sa = 0, da = 0; glGetIntegerv(GL_BLEND_SRC_RGB, &sr); glGetIntegerv(GL_BLEND_DST_RGB, &dr); glGetIntegerv(GL_BLEND_SRC_ALPHA, &sa); glGetIntegerv(GL_BLEND_DST_ALPHA, &da);
		glm::vec3 cam_right(view[0][0], view[1][0], view[2][0]), cam_up(view[0][1], view[1][1], view[2][1]); glEnable(GL_BLEND); glDepthMask(GL_FALSE);
		if(glowing) { common(p_glow, vp, l); set_scars(p_glow, l); u3(p_glow, "cam_right", cam_right); u3(p_glow, "cam_up", cam_up); glBindVertexArray(glow_vao); glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE); glDrawArraysInstanced(GL_TRIANGLES, 0, 6, lamp_count); }
		common(p_smoke, vp, l); u3(p_smoke, "cam_right", cam_right); u3(p_smoke, "cam_up", cam_up);
		glBindVertexArray(smoke_vao); glBindBuffer(GL_ARRAY_BUFFER, smoke_vbo); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(smoke.size() * sizeof(puff)), smoke.data(), GL_STREAM_DRAW); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
		glDrawArraysInstanced(GL_TRIANGLES, 0, 6, GLsizei(smoke.size() * 16)); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glBlendFuncSeparate(GLenum(sr), GLenum(dr), GLenum(sa), GLenum(da)); glBindBuffer(GL_ARRAY_BUFFER, 0);
	}
	if(!straight) dark.develop(screen, view, vp, eye, daylight{sky.dir, sky.sun * sky.sun_i / 3.f, sky.top, sky.low, sky.night, fog_near, fog_far});

	for(int i = 0; i < 7; ++i) { glActiveTexture(GLenum(GL_TEXTURE0 + i)); glBindTexture(GL_TEXTURE_2D, 0); } glActiveTexture(GLenum(active)); glBindVertexArray(0); glUseProgram(0); glDepthFunc(GLenum(func)); glClear(GL_DEPTH_BUFFER_BIT);
	if(!had_depth) glDisable(GL_DEPTH_TEST); if(had_cull) glEnable(GL_CULL_FACE); if(had_blend) glEnable(GL_BLEND);
}

std::optional<glm::vec3> renderer::on_screen(glm::vec3 spot) const {
	glm::vec3 w(spot.x, spot.z, -spot.y);
	auto p = seen * glm::vec4(w, 1.f);
	if(p.w <= 0.f || std::abs(p.x) > p.w || std::abs(p.y) > p.w || p.z > p.w)
		return std::nullopt;
	return glm::vec3(.5f + .5f * p.x / p.w, .5f - .5f * p.y / p.w, glm::distance(w, eye));
}

int32_t renderer::set_model(int32_t id, pile const& p) {
	if(id < 0) { id = int32_t(models.size()); models.emplace_back(); }
	auto& m = models[size_t(id)];
	if(!m.vao) { glGenVertexArrays(1, &m.vao); glGenBuffers(1, &m.vbo); glGenBuffers(1, &m.ibo); }
	glBindVertexArray(m.vao); glBindBuffer(GL_ARRAY_BUFFER, m.vbo); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(p.corners.size() * sizeof(pile::corner)), p.corners.data(), GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, nullptr); glVertexAttribPointer(2, 4, GL_BYTE, GL_TRUE, 24, reinterpret_cast<void*>(12)); glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, 24, reinterpret_cast<void*>(16)); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_FALSE, 24, reinterpret_cast<void*>(20));
	for(GLuint i : {0u, 2u, 3u, 4u}) glEnableVertexAttribArray(i);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(p.order.size() * 4), p.order.data(), GL_STATIC_DRAW); m.count = GLsizei(p.order.size());
	glBindVertexArray(0); glBindBuffer(GL_ARRAY_BUFFER, 0); return id;
}

} // namespace city_view
