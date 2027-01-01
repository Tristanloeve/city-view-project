#include "city_seat.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace city_view {

namespace {
constexpr float pi = 3.14159265f;
constexpr uint32_t gold = 0xe0ab2c, bronze = 0x4f6a58, iron = 0x2c2a29, wood = 0x6d4f30, copper = 0x6fa58c, slate = 0x4a4f57, red = 0xb5161b, skin = 0xd7a982;

float chance(int32_t a, int32_t b = 0) {
	float s = std::sin(float(a) * 12.9898f + float(b) * 78.233f) * 43758.5453f;
	return s - std::floor(s);
}
ring box(float x0, float y0, float x1, float y1) {
	return ring{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}
ring around(float x, float y, float r, int32_t n, float turn = 0.f) {
	ring q;
	for(int32_t i = 0; i < n; ++i)
		q.emplace_back(x + std::cos(turn + float(i) / float(n) * 2.f * pi) * r, y + std::sin(turn + float(i) / float(n) * 2.f * pi) * r);
	return q;
}
glm::u8vec4 windows(float storey, float height) { // one seed for the whole building, so wings that meet agree
	return glm::u8vec4(uint8_t(storey * 10.f), 1, 37, uint8_t(std::min(255.f, height * 2.f)));
}

// A small frame of its own, for things that are turned or sized
struct stand {
	pile& p;
	float x, y, z, turn, size;
	glm::vec3 at(float a, float b, float c) const {
		float k = std::cos(turn), s = std::sin(turn);
		return {x + (a * k - b * s) * size, y + (a * s + b * k) * size, z + c * size};
	}
	void block(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t colour) const {
		ring r;
		for(auto const& q : box(x0, y0, x1, y1))
			r.emplace_back(glm::vec2(at(q.x, q.y, 0.f)));
		p.block(r, z + z0 * size, z + z1 * size, colour, colour);
	}
};

// ---------- people ----------

void person(pile& p, float x, float y, uint32_t coat, float up = 0.f, uint32_t hat = 0x27221e) { // a little larger than life, to be seen from the air
	p.block(box(x - .32f, y - .42f, x + .32f, y + .42f), up, up + 1.75f, coat, coat);
	p.block(box(x - .2f, y - .2f, x + .2f, y + .2f), up + 1.75f, up + 2.15f, skin, skin);
	p.block(box(x - .25f, y - .25f, x + .25f, y + .25f), up + 2.1f, up + 2.4f, hat, hat);
}
void soldier(pile& p, float x, float y, uint32_t coat) {
	person(p, x, y, coat, 0.f, iron);
	p.block(box(x - .05f, y + .45f, x + .05f, y + .55f), .6f, 3.f, iron, iron);
}
void horse(stand const& s, uint32_t body, uint32_t rider, uint32_t head) { // facing along x
	s.block(-1.2f, -.35f, 1.2f, 1.2f, .35f, 2.f, body);
	for(float a : {-1.05f, .8f})
		for(float b : {-.3f, .1f})
			s.block(a, b, 0.f, a + .25f, b + .2f, 1.25f, body);
	s.block(1.f, -.2f, 1.7f, 1.6f, .2f, 2.8f, body);
	s.block(1.3f, -.17f, 2.5f, 2.2f, .17f, 2.95f, body);
	s.block(-1.45f, -.1f, .9f, -1.2f, .1f, 1.9f, body);
	s.block(-.35f, -.4f, 1.9f, .2f, .4f, 3.1f, rider);
	s.block(-.2f, -.18f, 3.1f, .12f, .18f, 3.5f, head);
	s.block(-.25f, -.22f, 3.45f, .17f, .22f, 3.85f, rider == head ? rider : gold);
}
void gun(pile& p, float x, float y) { // facing along x
	p.block(box(x, y - .25f, x + 3.4f, y + .25f), 1.f, 1.5f, iron, iron);
	p.block(box(x - 1.6f, y - .2f, x + .6f, y + .2f), .5f, 1.f, wood, wood);
	for(float s : {-.9f, .7f})
		p.block(box(x - .6f, y + s, x + .8f, y + s + .2f), 0.f, 1.5f, wood, wood);
}
void crowd(pile& p, glm::vec4 const& sq, glm::vec2 towards, int32_t n, bool marching) {
	static constexpr uint32_t coats[] = {0x3b3a44, 0x5a4636, 0x2f4258, 0x6b3430, 0x8a7b62, 0x44543c, 0xb9a78a, 0x7a2f3a};
	for(int32_t i = 0; i < n; ++i) {
		float x, y;
		if(marching) { // in columns along the front
			x = glm::mix(sq.x, sq.y, .5f) + float(i % 6) * 1.9f;
			y = sq.z + 4.f + float(i / 6) * (sq.w - sq.z - 8.f) / float(std::max(1, n / 6));
		} else { // thickest near the speaker
			float a = chance(i, 3) * 2.f * pi, r = 5.f + 24.f * chance(i, 7) * std::sqrt(chance(i, 11));
			x = towards.x + std::abs(std::cos(a)) * r;
			y = towards.y + std::sin(a) * r * 1.3f;
			if(x > sq.y || y < sq.z || y > sq.w)
				continue;
		}
		person(p, x, y, coats[size_t(i) % 8]);
	}
}

// ---------- flags ----------

// Flies along dx, dy from the top of its pole. Calm waves, the same on every pole.
void cloth(pile& p, float x, float y, float top, float wide, power const& w, float dx, float dy) {
	float high = wide * float(flag_picture::h) / float(flag_picture::w);
	auto at = [&](float u, float v) {
		float wave = std::sin(u * 7.f) * .07f * wide * u;
		return glm::vec3(x + dx * u * wide - dy * wave, y + dy * u * wide + dx * wave, top - v * high - u * u * wide * .06f);
	};
	constexpr int32_t cols = flag_picture::w, rows = flag_picture::h;
	for(int32_t r = 0; r < (w.flag.known ? rows : 1); ++r)
		for(int32_t c = 0; c < cols; ++c) {
			float v0 = w.flag.known ? float(r) / float(rows) : 0.f, v1 = w.flag.known ? float(r + 1) / float(rows) : 1.f, u0 = float(c) / float(cols), u1 = float(c + 1) / float(cols);
			p.quad(at(u0, v1), at(u1, v1), at(u1, v0), at(u0, v0), w.flag.known ? w.flag.colours[size_t(r * cols + c)] : w.colour);
		}
}
void flagpole(pile& p, float x, float y, float z, float high, float wide, power const& w, float dx = 0.f, float dy = 1.f) {
	p.walls(around(x, y, .05f * wide + .08f, 6), z, z + high, 0xe8e2d2);
	p.block(around(x, y, .12f * wide, 6), z + high, z + high + .2f * wide, gold, gold);
	cloth(p, x, y, z + high - .1f, wide, w, dx, dy);
}
void red_flag(pile& p, float x, float y, float z, float high, float wide) {
	p.walls(around(x, y, .15f, 5), z, z + high, wood);
	for(int32_t i = 0; i < 6; ++i) {
		auto at = [&](int32_t k, float drop) { float u = float(k) / 6.f; return glm::vec3(x + std::sin(u * 7.f) * .1f * wide * u, y + u * wide, z + high - drop); };
		p.quad(at(i, wide * .62f), at(i + 1, wide * .62f), at(i + 1, 0.f), at(i, 0.f), red);
	}
}
// A long banner hanging down a wall that faces along dx, dy
void banner(pile& p, float x, float y, float top, float bottom, float wide, glm::vec2 out, uint32_t edge, uint32_t middle, bool marked) {
	glm::vec2 side(-out.y, out.x);
	auto strip = [&](float a, float b, float lift, float z0, float z1, uint32_t c) {
		auto q = [&](float s) { return glm::vec2(x, y) + side * s + out * lift; };
		p.quad({q(a), z0}, {q(b), z0}, {q(b), z1}, {q(a), z1}, c);
	};
	strip(-wide * .5f, wide * .5f, .35f, bottom, top, edge);
	strip(-wide * .32f, wide * .32f, .45f, bottom + .6f, top - .4f, middle);
	strip(-wide * .6f, wide * .6f, .5f, top - .2f, top + .3f, gold);
	if(marked) // three plain bars, the mark of no real party
		for(int32_t i = 0; i < 3; ++i) {
			float z = bottom + wide * (.9f - .22f * float(i));
			strip(-wide * .32f, wide * .32f, .55f, z, z + wide * .1f, gold);
		}
}

// ---------- what sits on top ----------

void crown(pile& p, float x, float y, float z, float r) {
	p.walls(around(x, y, r, 16), z, z + r * .42f, gold);
	p.walls(around(x, y, r * 1.06f, 16), z, z + r * .12f, 0xf0c860);
	p.lid(around(x, y, r * .98f, 16), z + r * .2f, 0x8c1a2b);
	for(int32_t i = 0; i < 8; ++i) { // arches that meet under an orb
		float a = float(i) * pi * .25f, c = std::cos(a), s = std::sin(a), w = r * .13f;
		glm::vec2 side(-s * w, c * w);
		float prof[][2] = {{1.f, .42f}, {1.16f, .85f}, {.95f, 1.25f}, {.45f, 1.45f}, {.06f, 1.35f}};
		for(int32_t k = 0; k < 4; ++k) {
			glm::vec2 q0 = glm::vec2(x, y) + glm::vec2(c, s) * r * prof[k][0], q1 = glm::vec2(x, y) + glm::vec2(c, s) * r * prof[k + 1][0];
			p.quad({q0 - side, z + r * prof[k][1]}, {q0 + side, z + r * prof[k][1]}, {q1 + side, z + r * prof[k + 1][1]}, {q1 - side, z + r * prof[k + 1][1]}, gold);
		}
		p.loft(around(x + c * r, y + s * r, w * 1.5f, 4, a), z + r * .42f, around(x + c * r * 1.05f, y + s * r * 1.05f, .02f, 4, a), z + r * .85f, gold);
	}
	p.loft(around(x, y, r * .1f, 8), z + r * 1.3f, around(x, y, r * .24f, 8), z + r * 1.52f, gold);
	p.loft(around(x, y, r * .24f, 8), z + r * 1.52f, around(x, y, .02f, 8), z + r * 1.76f, gold);
	p.block(box(x - r * .05f, y - r * .05f, x + r * .05f, y + r * .05f), z + r * 1.7f, z + r * 2.2f, gold, gold);
	p.block(box(x - r * .05f, y - r * .18f, x + r * .05f, y + r * .18f), z + r * 1.94f, z + r * 2.04f, gold, gold);
}
void star(pile& p, float x, float y, float z, float r) { // five points, facing both along x and across it
	for(int32_t across = 0; across < 2; ++across) {
		auto at = [&](float a, float k, float deep) {
			float u = std::sin(a) * r * k, v = std::cos(a) * r * k;
			return across ? glm::vec3(x + u, y + deep, z + v) : glm::vec3(x + deep, y + u, z + v);
		};
		for(int32_t i = 0; i < 10; ++i) {
			float a = float(i) * pi * .2f, b = float(i + 1) * pi * .2f, ka = i % 2 ? .42f : 1.f, kb = i % 2 ? 1.f : .42f;
			for(float side : {-1.f, 1.f}) {
				glm::vec3 top = across ? glm::vec3(x, y + side * r * .22f, z) : glm::vec3(x + side * r * .22f, y, z);
				p.quad(top, at(a, ka, 0.f), at(b, kb, 0.f), at(b, kb, 0.f), i % 2 ? 0xd0181c : 0xe23a30);
			}
		}
	}
}

// ---------- the building ----------

struct dress { // the materials a government prefers
	uint32_t wall, trim, foot, roof;
	bool flat; // a parapet in place of a roof
};
bool own_way(power const& w) { // fascists and communists built much the same all over the world
	return w.by != rule::fascist && w.by != rule::communist;
}
bool european(manner m) {
	return m == manner::northern || m == manner::southern || m == manner::new_world;
}
dress dress_of(power const& w, manner m) {
	bool royal = w.by == rule::crown, free = w.by == rule::republic;
	if(own_way(w))
		switch(m) {
		case manner::southern:
			return royal ? dress{0xd99a63, 0xf5e9cd, 0xb39a76, 0xb9684c, false} : free ? dress{0xf0e4cc, 0xfcf7ea, 0xbba98a, 0xb9684c, false} : dress{0xd3b184, 0xe2cba3, 0x9f8a68, 0xa65a43, false};
		case manner::arab:
			return royal ? dress{0xe6c98f, 0xfaf0d6, 0xb0935f, 0x2f8f96, true} : free ? dress{0xeee4cf, 0xfdf9ee, 0xbfae8c, 0x6f9a8c, true} : dress{0xcfb384, 0xdcc59b, 0xa58a60, 0xb79c6e, true};
		case manner::east_asian:
			return royal ? dress{0xb23a2a, 0xe8d5a8, 0xc4bba6, 0xd29a2a, false} : free ? dress{0xe9e0cd, 0x8a3b2c, 0xb9b09c, 0x4f5f66, false} : dress{0xc2b59c, 0x6d5140, 0xa39a88, 0x5f625f, false};
		case manner::indian:
			return royal ? dress{0xb85f45, 0xf3e8d4, 0x8c4836, 0xf3ecdf, true} : free ? dress{0xe8d5b0, 0xfaf1dd, 0xb58f68, 0xd8c6a0, true} : dress{0xcda57a, 0xdcbd94, 0xa07a56, 0xb9946a, true};
		case manner::african:
			return royal ? dress{0xb06f3f, 0xe3c28a, 0x85502c, 0x8f5a33, true} : free ? dress{0xd6b27c, 0xf0dcb0, 0xa37a4a, 0xb08a58, true} : dress{0xa87d50, 0xba9160, 0x82603c, 0x8b6a44, true};
		case manner::new_world:
			if(free)
				return {0xf3f0e6, 0xffffff, 0xc6c0b0, 0xd9d6cc, false};
			break;
		default: break;
		}
	switch(w.by) {
	case rule::crown: return {0xe0b868, 0xf3e6c2, 0xa89878, copper, false};
	case rule::republic: return {0xece7da, 0xfaf7ef, 0xb5afa2, 0x5c7f86, false};
	case rule::fascist: return {0xa9a79f, 0xc9c6bb, 0x77756f, 0x5b5c5e, true};
	case rule::communist: return {0xcdb48d, 0xe5d5b3, 0x8b4232, 0x8c4a38, false};
	default: return {0xc8bda6, 0xd9d0bb, 0x958b78, slate, false};
	}
}

// An onion or a half ball, by how far it bulges
void dome(pile& p, float x, float y, float z, float r, float high, uint32_t colour, float bulge = 0.f, uint32_t tip = gold) {
	float last = r, up = 0.f;
	for(int32_t i = 1; i <= 8; ++i) {
		float t = float(i) / 8.f, now = r * (std::cos(t * pi * .5f) + bulge * std::sin(t * pi) * (1.f - t) * 1.6f), here = high * (bulge > 0.f ? t : std::sin(t * pi * .5f));
		p.loft(around(x, y, std::max(last, .05f), 16), z + up, around(x, y, std::max(now, .05f), 16), z + here, colour);
		last = now;
		up = here;
	}
	p.loft(around(x, y, r * .06f + .1f, 6), z + high * .96f, around(x, y, .04f, 6), z + high * .96f + r * .7f, tip);
	p.loft(around(x, y, .05f, 6), z + high + r * .1f, around(x, y, r * .11f + .1f, 6), z + high + r * .22f, tip);
	p.loft(around(x, y, r * .11f + .1f, 6), z + high + r * .22f, around(x, y, .05f, 6), z + high + r * .36f, tip);
}
// A dark opening with a pointed top in a wall that faces along x, in a pale frame
void arch(pile& p, float x, float y, float z, float wide, float high, uint32_t frame) {
	auto leaf = [&](float lift, float half, float top, uint32_t c) {
		float shoulder = z + (top - z) * .62f;
		p.quad({x + lift, y - half, z}, {x + lift, y + half, z}, {x + lift, y + half, shoulder}, {x + lift, y - half, shoulder}, c);
		p.quad({x + lift, y - half, shoulder}, {x + lift, y + half, shoulder}, {x + lift, y + half * .68f, shoulder + (top - shoulder) * .6f}, {x + lift, y - half * .68f, shoulder + (top - shoulder) * .6f}, c);
		p.quad({x + lift, y - half * .68f, shoulder + (top - shoulder) * .6f}, {x + lift, y + half * .68f, shoulder + (top - shoulder) * .6f}, {x + lift, y, top}, {x + lift, y, top}, c);
	};
	leaf(.12f, wide * .5f + .55f, z + high + .7f, frame);
	leaf(.22f, wide * .5f, z + high, 0x3a322c);
}
// A roof with long eaves that turn up, over a rectangle
void swept_roof(pile& p, float x0, float y0, float x1, float y1, float z, float rise, float eaves, uint32_t tile, uint32_t edge) {
	auto r = [&](float by) { return box(x0 - by, y0 - by, x1 + by, y1 + by); };
	float low = std::min(x1 - x0, y1 - y0) * .5f;
	p.loft(r(eaves * .3f), z - .9f, r(eaves), z, edge); // the underside
	p.walls(r(eaves), z, z + .5f, edge);
	p.loft(r(eaves), z + .5f, r(eaves * .2f), z + rise * .24f + .5f, tile);
	p.loft(r(eaves * .2f), z + rise * .24f + .5f, r(-low * .55f), z + rise * .62f, tile);
	p.loft(r(-low * .55f), z + rise * .62f, r(-low * .94f), z + rise, tile);
	p.block(r(-low * .93f), z + rise - .3f, z + rise + .7f, edge, edge);
	for(float a : {x0 - eaves, x1 + eaves}) // the corners
		for(float b : {y0 - eaves, y1 + eaves})
			p.loft(around(a, b, .5f, 4), z + .2f, around(a + (a < x0 ? -.5f : .5f), b + (b < y0 ? -.5f : .5f), .05f, 4), z + 2.f, edge);
}
// A tapering tower of clay with the ends of its beams showing
void clay_tower(pile& p, float x, float y, float z, float r, float high, uint32_t clay, uint32_t tip) {
	p.loft(around(x, y, r, 10), z, around(x, y, r * .62f, 10), z + high * .8f, clay);
	p.loft(around(x, y, r * .62f, 10), z + high * .8f, around(x, y, .12f, 10), z + high, clay);
	for(int32_t k = 1; k < 5; ++k)
		for(int32_t i = 0; i < 6; ++i) {
			float a = (float(i) + .5f * float(k % 2)) / 6.f * 2.f * pi, rr = r * (1.f - .095f * float(k)) + .5f;
			p.block(around(x + std::cos(a) * rr, y + std::sin(a) * rr, .17f, 4), z + high * .16f * float(k), z + high * .16f * float(k) + .35f, wood, wood);
		}
	p.loft(around(x, y, .1f, 6), z + high - .3f, around(x, y, .55f, 6), z + high + .5f, tip);
	p.loft(around(x, y, .55f, 6), z + high + .5f, around(x, y, .05f, 6), z + high + 1.4f, tip);
}

// What rises over the palace where people don't build spires. Lower and plainer where nobody rules.
void local_tower(pile& p, seat const& s, power const& w, dress const& d) {
	float x = s.tower.x, y = s.tower.y, half = s.tower.z, roof = s.wings[0].height;
	bool grand = w.by != rule::elsewhere;
	uint32_t tip = w.by == rule::crown ? gold : d.trim;
	float high = (s.tower.w - roof) * (grand ? 1.f : .55f); // over the roof
	auto sq = [&](float h) { return box(x - h, y - h, x + h, y + h); };
	switch(s.built) {
	case manner::arab: {
		float r = half * (grand ? 1.45f : 1.1f);
		p.block(sq(r + 1.f), roof - 1.f, roof + 4.f, d.wall, d.trim);
		p.walls(around(x, y, r, 16), roof + 4.f, roof + 4.f + high * .22f, d.wall, windows(high * .24f, roof + 4.f + high * .22f));
		p.block(around(x, y, r + .5f, 16), roof + 3.8f + high * .22f, roof + 4.6f + high * .22f, d.trim, d.trim);
		dome(p, x, y, roof + 4.6f + high * .22f, r, high * .5f, d.roof, .32f, tip);
		if(grand)
			for(float e : {s.wings[0].y0 + 2.4f, s.wings[0].y1 - 2.4f}) { // corner pavilions
				p.block(around(s.wings[0].x1 - 2.4f, e, 2.6f, 8), 0.f, roof + 5.f, d.trim, d.trim);
				dome(p, s.wings[0].x1 - 2.4f, e, roof + 5.f, 2.5f, 4.2f, d.roof, .32f, tip);
			}
		break;
	}
	case manner::indian: {
		auto pavilion = [&](float a, float b, float z, float r) { // a dome on slender pillars
			p.block(box(a - r, b - r, a + r, b + r), z, z + .7f, d.trim, d.trim);
			for(float i : {-.72f, .72f})
				for(float j : {-.72f, .72f})
					p.block(box(a + i * r - .22f, b + j * r - .22f, a + i * r + .22f, b + j * r + .22f), z + .7f, z + .7f + r * 1.5f, d.trim, d.trim);
			p.block(box(a - r * 1.25f, b - r * 1.25f, a + r * 1.25f, b + r * 1.25f), z + .7f + r * 1.5f, z + 1.2f + r * 1.5f, d.trim, d.trim);
			dome(p, a, b, z + 1.2f + r * 1.5f, r * .95f, r * 1.15f, d.roof, .22f, tip);
		};
		float r = half * (grand ? 1.3f : .9f);
		p.block(sq(r + 2.f), roof - 1.f, roof + high * .2f, d.wall, d.trim, windows(high * .2f, roof + high * .2f));
		p.walls(around(x, y, r, 16), roof + high * .2f, roof + high * .34f, d.trim);
		dome(p, x, y, roof + high * .34f, r, high * .42f, d.roof, .26f, tip);
		if(grand) {
			for(float a : {-1.f, 1.f})
				for(float b : {-1.f, 1.f})
					pavilion(x + a * (r + .6f), y + b * (r + .6f), roof + high * .2f, 1.7f);
			for(float e : {.02f, .25f, .75f, .98f})
				pavilion(s.wings[0].x1 - 3.f, glm::mix(s.wings[0].y0 + 3.f, s.wings[0].y1 - 3.f, e), roof + 1.f, 2.2f);
		}
		break;
	}
	case manner::east_asian: {
		float z = roof + 3.f, h = half * 1.9f;
		int32_t floors = grand ? 2 : 1;
		for(int32_t i = 0; i < floors; ++i) { // upper halls, each smaller than the one below
			float deep = h * .55f, up = high * .2f;
			p.walls(box(x - deep, y - h, x + deep, y + h), z, z + up, d.wall, windows(up, z + up));
			for(float a : {-1.f, 1.f})
				for(int32_t k = 0; k <= 4; ++k)
					p.block(around(x + a * deep, y - h + float(k) * h * .5f, .4f, 6), z, z + up, 0x8f2f22, 0x8f2f22);
			swept_roof(p, x - deep, y - h, x + deep, y + h, z + up, high * .2f, 2.8f, d.roof, tip);
			z += high * (i + 1 < floors ? .3f : .2f) + up * .3f;
			h *= .72f;
		}
		break;
	}
	case manner::african: {
		uint32_t egg = w.by == rule::crown ? gold : 0xf2ead6; // ostrich eggs on the points
		clay_tower(p, x, y, roof - 2.f, half * 1.1f, high * (grand ? .95f : .8f), d.wall, egg);
		if(grand)
			for(float e : {-1.f, 1.f})
				clay_tower(p, x, y + e * half * 2.3f, roof - 2.f, half * .8f, high * .62f, d.wall, egg);
		break;
	}
	case manner::southern: { // a bell tower with an open storey and a low roof
		float shaft = s.tower.w * (grand ? .66f : .52f), open = half * 1.5f;
		p.walls(sq(half), 0.f, shaft, d.wall, windows(5.f, shaft - 7.f));
		p.block(sq(half + .7f), shaft, shaft + .9f, d.trim, d.trim);
		p.walls(sq(half * .5f), shaft + .9f, shaft + .9f + open, 0x4a4038);
		for(float a : {-1.f, 0.f, 1.f})
			for(float b : {-1.f, 0.f, 1.f})
				if(a != 0.f || b != 0.f)
					p.block(box(x + a * half * .82f - .7f, y + b * half * .82f - .7f, x + a * half * .82f + .7f, y + b * half * .82f + .7f), shaft + .9f, shaft + .9f + open, d.wall, d.wall);
		p.block(sq(half + .5f), shaft + .9f + open, shaft + 2.f + open, d.trim, d.trim);
		p.loft(sq(half + 1.f), shaft + 2.f + open, sq(.15f), shaft + 2.f + open + half * (grand ? 1.3f : .7f), d.roof);
		float top = shaft + 1.7f + open + half * (grand ? 1.3f : .7f);
		if(w.by == rule::crown)
			crown(p, x, y, top, 2.f);
		else if(grand)
			dome(p, x, y, top, .8f, 1.2f, gold);
		break;
	}
	case manner::new_world: { // a dome on a ring of columns
		float r = half * (grand ? 1.5f : 1.f), z = roof + 4.f;
		p.block(sq(r + 1.5f), roof - 1.f, z, d.wall, d.trim);
		p.walls(around(x, y, r * .8f, 16), z, z + high * .3f, d.wall, windows(high * .3f, z + high * .3f));
		for(auto const& q : around(x, y, r * .97f, 16))
			p.walls(around(q.x, q.y, .42f, 6), z, z + high * .3f, d.trim);
		p.block(around(x, y, r * 1.08f, 16), z + high * .3f, z + high * .3f + 1.f, d.trim, d.trim);
		p.walls(around(x, y, r * .86f, 16), z + high * .3f + 1.f, z + high * .38f, d.wall);
		float top = z + high * .38f;
		dome(p, x, y, top, r * .86f, high * .28f, w.by == rule::crown ? copper : d.roof, 0.f, d.trim);
		top += high * .26f;
		if(w.by == rule::crown)
			crown(p, x, y, top, 2.f);
		else if(grand) {
			p.block(around(x, y, r * .24f, 8), top, top + high * .1f, d.trim, d.trim);
			dome(p, x, y, top + high * .1f, r * .24f, r * .3f, d.roof);
		}
		break;
	}
	default: break;
	}
}

// The front where there never were any columns or gables. True if it has been built.
bool local_front(pile& p, seat const& s, power const& w, dress const& d) {
	auto const& f = s.wings[0];
	float x = f.x1, h = f.height, mid = (f.y0 + f.y1) * .5f, half = std::min(14.f, (f.y1 - f.y0) * .16f);
	bool grand = w.by != rule::elsewhere;
	uint32_t shine = w.by == rule::crown ? gold : d.trim;
	auto along = [&](float step, float clear, auto&& put) {
		for(float e : {-1.f, 1.f})
			for(float y = clear; y < (f.y1 - f.y0) * .5f - 1.5f; y += step)
				put(mid + e * y);
	};
	switch(s.built) {
	case manner::arab:
	case manner::indian: { // a tall gate with a deep arch, smaller arches beside it
		float top = h + (grand ? 6.f : 2.f), out = 3.f;
		p.block(box(x - 3.f, mid - half * .8f, x + out, mid + half * .8f), 0.f, top, d.wall, d.trim);
		p.block(box(x - 3.2f, mid - half * .8f - .4f, x + out + .4f, mid + half * .8f + .4f), top, top + 1.f, shine, d.trim);
		for(float e : {-1.f, 1.f}) {
			p.block(around(x + out - .4f, mid + e * half * .8f, 1.3f, 8), 0.f, top + 2.5f, d.trim, d.trim);
			dome(p, x + out - .4f, mid + e * half * .8f, top + 2.5f, 1.4f, 2.2f, d.roof, .3f, shine);
		}
		arch(p, x + out, mid, .6f, half * .95f, top - 3.f, shine);
		along(5.2f, half + 2.6f, [&](float y) {
			arch(p, x + .4f, y, 2.4f, 2.8f, h * .44f, d.trim);
			arch(p, x + .4f, y, h * .6f, 2.f, h * .26f, d.trim);
		});
		for(float y = f.y0 + .8f; y < f.y1; y += 2.2f) // teeth along the top of the wall
			p.block(box(x - .5f, y - .6f, x + .3f, y + .6f), h + 2.f, h + 3.4f, d.trim, d.trim);
		for(int32_t i = 0; i < 3; ++i)
			p.block(box(x + out, mid - half * .8f - 1.f + float(i), x + out + 3.f - float(i), mid + half * .8f + 1.f - float(i)), 0.f, float(i + 1) * .25f, 0xd9cdb2, 0xe2d8c0);
		return true;
	}
	case manner::east_asian: { // pillars under the eaves, on a terrace with a broad stair
		uint32_t pillar = w.by == rule::republic ? 0x7a3a2c : 0xa33424;
		p.block(box(x, f.y0 - 1.f, x + 5.f, f.y1 + 1.f), 0.f, 1.8f, d.foot, 0xd5cdb9);
		for(int32_t i = 0; i < 6; ++i)
			p.block(box(x + 5.f, mid - 9.f, x + 8.f - float(i) * .5f, mid + 9.f), 0.f, 1.8f * float(i + 1) / 6.f, 0xcfc7b3, 0xdcd4c0);
		for(float y = f.y0 + 1.f; y <= f.y1 - .9f; y += (f.y1 - f.y0 - 2.f) / std::floor((f.y1 - f.y0) / 5.f))
			p.block(around(x + 3.6f, y, .62f, 8), 1.8f, h - .6f, pillar, pillar);
		p.block(box(x + 3.1f, f.y0, x + 4.1f, f.y1), h - 1.8f, h - .8f, w.by == rule::crown ? 0x2f6f6a : d.trim, d.trim);
		swept_roof(p, x - 1.f, f.y0, x + 4.f, f.y1, h - .6f, 2.4f, 1.8f, d.roof, shine);
		if(grand) { // a second roof over the entrance
			p.walls(box(x - 2.f, mid - 9.f, x + 4.f, mid + 9.f), h - .5f, h + 2.5f, d.wall);
			swept_roof(p, x - 3.f, mid - 9.f, x + 4.4f, mid + 9.f, h + 2.5f, 5.f, 2.f, d.roof, shine);
			p.block(box(x + 4.3f, mid - 3.f, x + 4.7f, mid + 3.f), h - 3.4f, h - .9f, 0x24443f, gold);
		}
		along(5.f, 2.5f, [&](float y) { p.block(box(x, y - 1.5f, x + .3f, y + 1.5f), 1.8f, h * .5f, 0x5a3324, 0x5a3324); });
		return true;
	}
	case manner::african: { // clay buttresses that end in points above the wall
		along(5.6f, half * .75f, [&](float y) {
			p.loft(box(x - .5f, y - 1.3f, x + 2.2f, y + 1.3f), 0.f, box(x - .5f, y - .7f, x + .7f, y + .7f), h + 1.5f, d.wall);
			p.loft(box(x - .5f, y - .7f, x + .7f, y + .7f), h + 1.5f, around(x + .1f, y, .05f, 4, -2.356f), h + (grand ? 5.f : 3.f), d.wall);
			for(float z : {h * .45f, h * .65f, h * .85f})
				p.block(box(x + .6f, y + 1.6f, x + 2.f, y + 2.f), z, z + .4f, wood, wood);
			p.block(box(x, y + 2.1f, x + .25f, y + 3.5f), h * .5f, h * .68f, 0x3a2c20, d.trim);
		});
		p.block(box(x - 1.f, mid - half * .6f, x + 3.2f, mid + half * .6f), 0.f, h * .9f, d.wall, d.trim);
		p.block(box(x - 1.f, mid - half * .6f - .3f, x + 3.5f, mid + half * .6f + .3f), h * .9f, h * .9f + 1.f, shine, d.trim);
		arch(p, x + 3.2f, mid, .3f, half * .55f, h * .62f, d.trim);
		return true;
	}
	default: return false;
	}
}

void tower(pile& p, seat const& s, power const& w, dress const& d) {
	if(own_way(w) && s.built != manner::northern) {
		local_tower(p, s, w, d);
		return;
	}
	float x = s.tower.x, y = s.tower.y, half = s.tower.z, high = s.tower.w, k = half / 8.f;
	auto sq = [&](float h) { return box(x - h, y - h, x + h, y + h); };
	auto oct = [&](float r) { return around(x, y, r, 8, pi / 8.f); };
	auto ledge = [&](float h, float z, uint32_t c) { p.block(sq(h), z, z + 1.1f, c, c); };
	auto clocks = [&](float h, float z, float r) {
		for(int32_t i = 0; i < 4; ++i) {
			float a = float(i) * pi * .5f;
			glm::vec2 out(std::cos(a), std::sin(a)), side(-out.y, out.x);
			auto disc = [&](float rr, float lift, uint32_t c) {
				glm::vec2 m = glm::vec2(x, y) + out * (h + lift);
				for(int32_t j = 0; j < 16; ++j) {
					float b = float(j) / 8.f * pi, e = float(j + 1) / 8.f * pi;
					p.quad({m, z}, {m + side * std::cos(b) * rr, z + std::sin(b) * rr}, {m + side * std::cos(e) * rr, z + std::sin(e) * rr}, {m, z}, c);
				}
			};
			disc(r, .15f, gold);
			disc(r * .86f, .25f, 0xf7f3e6);
			glm::vec2 m = glm::vec2(x, y) + out * (h + .35f);
			p.quad({m - side * r * .06f, z}, {m + side * r * .06f, z}, {m + side * r * .06f, z + r * .7f}, {m - side * r * .06f, z + r * .7f}, iron);
			p.quad({m, z - r * .06f}, {m + side * r * .5f, z - r * .06f}, {m + side * r * .5f, z + r * .06f}, {m, z + r * .06f}, iron);
		}
	};
	float shaft = high * (w.by == rule::fascist ? .68f : .5f);
	p.walls(sq(half), 0.f, shaft, d.wall, windows(5.f, shaft - 7.f));

	if(w.by == rule::fascist) { // a blunt block with ribs and no spire
		for(float a = -half + 1.f; a <= half - .9f; a += (2.f * half - 2.f) / 5.f)
			for(float e : {-1.f, 1.f}) {
				p.block(box(std::min(x + e * half, x + e * (half + .9f)), y + a - .6f, std::max(x + e * half, x + e * (half + .9f)), y + a + .6f), 0.f, shaft, d.trim, d.trim);
				p.block(box(x + a - .6f, std::min(y + e * half, y + e * (half + .9f)), x + a + .6f, std::max(y + e * half, y + e * (half + .9f))), 0.f, shaft, d.trim, d.trim);
			}
		p.block(sq(half + 1.6f), shaft, shaft + 3.f, d.trim, d.roof);
		p.block(sq(half * .72f), shaft + 3.f, shaft + 7.f, d.wall, d.roof);
		for(int32_t i = 0; i < 4; ++i) {
			float a = float(i) * pi * .5f;
			glm::vec2 out(std::cos(a), std::sin(a));
			banner(p, x + out.x * (half + .9f), y + out.y * (half + .9f), shaft - 1.f, shaft * .5f, half * .95f, out, 0x17171a, w.colour, true);
		}
		flagpole(p, x, y, shaft + 7.f, high - shaft - 7.f, 11.f * k, w);
		return;
	}
	for(float a : {-1.f, 1.f}) // corner strips
		for(float b : {-1.f, 1.f})
			p.block(box(x + a * half - .9f, y + b * half - .9f, x + a * half + .9f, y + b * half + .9f), 0.f, shaft, d.trim, d.trim);
	ledge(half + 1.2f, shaft, d.trim);

	if(w.by == rule::communist) { // in steps, with the star on the last
		float z = shaft + 1.1f;
		for(auto step : {glm::vec2(.76f, .14f), glm::vec2(.52f, .11f), glm::vec2(.3f, .09f)}) {
			float h = half * step.x, up = high * step.y;
			p.walls(sq(h), z, z + up, d.wall, windows(5.f, z + up));
			ledge(h + .7f, z + up, d.trim);
			for(float a : {-1.f, 1.f})
				for(float b : {-1.f, 1.f})
					p.loft(around(x + a * h * 1.12f, y + b * h * 1.12f, .8f * k, 4, pi * .25f), z, around(x + a * h * 1.12f, y + b * h * 1.12f, .05f, 4, pi * .25f), z + up * .8f, d.trim);
			z += up + 1.1f;
		}
		p.loft(sq(1.f * k), z, sq(.3f * k), high - 7.f * k, d.trim);
		star(p, x, y, high - 1.f * k, 7.f * k);
		for(int32_t i = 0; i < 4; ++i) {
			float a = float(i) * pi * .5f;
			glm::vec2 out(std::cos(a), std::sin(a));
			banner(p, x + out.x * (half + .2f), y + out.y * (half + .2f), shaft - 1.5f, shaft * .67f, half * .9f, out, red, red, false);
		}
		return;
	}
	if(w.by == rule::elsewhere) { // nothing but a low roof
		p.loft(sq(half + .8f), shaft + 1.1f, sq(.2f), shaft + 1.1f + high * .16f, d.roof);
		return;
	}
	// a lantern and a copper spire, as on the real one
	float z = shaft + 1.1f, lantern = high * .13f;
	p.walls(oct(half * .8f), z, z + lantern, d.wall, windows(lantern * 1.2f, z + lantern));
	for(auto const& q : oct(half * .86f))
		p.walls(around(q.x, q.y, .6f * k, 6), z, z + lantern, d.trim);
	p.block(oct(half * .98f), z + lantern, z + lantern + 1.f, d.trim, d.trim);
	for(float a : {-1.f, 1.f})
		for(float b : {-1.f, 1.f}) { // urns on the corners
			bool royal = w.by == rule::crown;
			p.loft(around(x + a * half, y + b * half, .7f * k, 6), z, around(x + a * half, y + b * half, 1.5f * k, 6), z + 2.6f * k, royal ? gold : d.trim);
			p.loft(around(x + a * half, y + b * half, 1.5f * k, 6), z + 2.6f * k, around(x + a * half, y + b * half, .05f, 6), z + 5.4f * k, royal ? gold : d.trim);
		}
	clocks(half, shaft - 6.f * k, 3.4f * k);
	z += lantern + 1.f;
	float tip = high - (w.by == rule::crown ? 9.f : 5.f) * k, span = tip - z;
	float prof[][2] = {{.9f, 0.f}, {.82f, .14f}, {.45f, .3f}, {.3f, .42f}, {.38f, .5f}, {.2f, .62f}, {.05f, 1.f}};
	for(int32_t i = 0; i < 6; ++i)
		p.loft(oct(half * prof[i][0]), z + span * prof[i][1], oct(half * prof[i + 1][0]), z + span * prof[i + 1][1], copper);
	if(w.by == rule::crown) {
		p.block(oct(half * .42f), z + span * .5f, z + span * .5f + .9f, gold, gold);
		crown(p, x, y, tip - .5f, 4.4f * k);
	} else { // a ball and a vane
		p.loft(around(x, y, .3f, 8), tip, around(x, y, 1.3f * k, 8), tip + 1.3f * k, gold);
		p.loft(around(x, y, 1.3f * k, 8), tip + 1.3f * k, around(x, y, .1f, 8), tip + 2.6f * k, gold);
		p.quad({x - .15f, y - 1.8f * k, tip + 3.f * k}, {x - .15f, y + 1.8f * k, tip + 3.2f * k}, {x - .15f, y + 1.8f * k, tip + 4.2f * k}, {x - .15f, y - 1.8f * k, tip + 3.8f * k}, gold);
		p.walls(around(x, y, .15f, 4), tip + 2.4f * k, high, gold);
	}
}

void relief(pile& p, float x, float y, float z, float wide, float high, int32_t kind) { // workers in bronze on a stone slab
	p.block(box(x, y - wide * .5f, x + .5f, y + wide * .5f), z, z + high, 0xe9dcc0, 0xe9dcc0);
	constexpr uint32_t metal = 0x7c4a2b, dark = 0x5d351f;
	auto piece = [&](float a, float b, float c, float e, uint32_t colour) { // as shares of the slab
		p.block(box(x + .5f, y + a * wide, x + 1.2f, y + c * wide), z + b * high, z + e * high, colour, colour);
	};
	for(int32_t i = 0; i < 3; ++i) {
		float m = -.3f + .3f * float(i), lean = i == 1 ? .06f : 0.f;
		piece(m - .08f, .08f, m - .015f, .4f, metal);
		piece(m + .015f, .08f, m + .08f, .4f, metal);
		piece(m - .095f, .4f, m + .095f, .7f + lean, i == 1 ? dark : metal);
		piece(m - .045f, .72f + lean, m + .045f, .84f + lean, metal);
		piece(m + .095f, .6f, m + .135f, .86f + lean, metal); // an arm raised with a tool
		if((i + kind) % 2)
			piece(m + .06f, .86f + lean, m + .17f, .93f + lean, dark); // hammer
		else
			for(float a : {.085f, .115f, .145f}) // ears of corn
				piece(m + a, .86f + lean, m + a + .018f, .96f, 0xb58a3a);
	}
}

void front(pile& p, seat const& s, power const& w, dress const& d) {
	auto const& f = s.wings[0];
	float x = f.x1, h = f.height, mid = (f.y0 + f.y1) * .5f, half = std::min(14.f, (f.y1 - f.y0) * .16f);
	if(own_way(w) && local_front(p, s, w, d))
		return;
	constexpr float bay = 6.9f; // three windows
	auto face = [&](float y) { // wings at the ends may stand further out
		float most = x;
		for(auto const& q : s.wings)
			if(y > q.y0 && y < q.y1)
				most = std::max(most, q.x1);
		return most;
	};
	if(w.by == rule::fascist) { // one row of square pillars from end to end
		for(float y = f.y0 + 2.f; y <= f.y1 - 1.9f; y += (f.y1 - f.y0 - 4.f) / std::floor((f.y1 - f.y0) / 5.8f))
			p.block(box(x + 2.4f, y - 1.1f, x + 4.6f, y + 1.1f), 0.f, h - 1.f, d.trim, d.trim);
		p.block(box(x - .5f, f.y0, x + 5.4f, f.y1), h - 1.f, h + 4.5f, d.trim, d.roof);
		p.block(box(x, f.y0, x + 5.6f, f.y1), 0.f, .9f, d.foot, d.foot);
		int32_t n = 7;
		for(int32_t i = 0; i < n; ++i) {
			float y = f.y0 + (float(i) + .5f) / float(n) * (f.y1 - f.y0);
			banner(p, x + 5.4f, y, h + 3.6f, 4.f, i == n / 2 ? 7.5f : 5.2f, {1.f, 0.f}, 0x17171a, w.colour, true);
		}
		return;
	}
	for(float y = std::ceil(f.y0 / bay) * bay; y < f.y1; y += bay)
		if(std::abs(y - mid) > half + 1.f)
			p.block(box(face(y), y - .55f, face(y) + .6f, y + .55f), 5.f, h - 1.2f, d.trim, d.trim);
	// steps, columns and a gable in the middle
	float out = 5.5f;
	for(int32_t i = 0; i < 4; ++i)
		p.block(box(x, mid - half - 3.f + float(i), x + out + 4.f - float(i), mid + half + 3.f - float(i)), float(i) * .5f, float(i + 1) * .5f, 0xcfc6b2, 0xd9d1be);
	p.block(box(x, mid - half, x + out, mid + half), 2.f, 7.f, d.foot, d.trim, windows(5.5f, 7.f));
	for(int32_t i = 0; i < 6; ++i) {
		float y = mid - half + 1.4f + float(i) * (2.f * half - 2.8f) / 5.f;
		p.block(box(x + out - 2.5f, y - 1.2f, x + out - .1f, y + 1.2f), 7.f, 7.8f, d.trim, d.trim);
		p.loft(around(x + out - 1.3f, y, 1.05f, 10), 7.8f, around(x + out - 1.3f, y, .9f, 10), h - 2.f, d.trim);
		p.block(box(x + out - 2.5f, y - 1.2f, x + out - .1f, y + 1.2f), h - 2.f, h - 1.2f, w.by == rule::crown ? gold : d.trim, d.trim);
	}
	p.block(box(x - 2.f, mid - half - .6f, x + out + .5f, mid + half + .6f), h - 1.2f, h + 1.2f, d.trim, d.trim);
	float a = mid - half - .6f, b = mid + half + .6f, peak = h + 1.2f + half * .5f;
	for(float e : {x + out + .5f, x + out - .4f})
		p.quad({e, a, h + 1.2f}, {e, b, h + 1.2f}, {e, mid, peak}, {e, mid, peak}, d.trim);
	p.quad({x + out - .35f, a + 2.5f, h + 1.6f}, {x + out + .55f, b - 2.5f, h + 1.6f}, {x + out + .55f, mid, peak - 1.f}, {x + out + .55f, mid, peak - 1.f}, d.wall);
	p.quad({x - 12.f, a, h + 1.2f}, {x + out + .7f, a, h + 1.2f}, {x + out + .7f, mid, peak}, {x - 12.f, mid, peak}, d.roof);
	p.quad({x + out + .7f, b, h + 1.2f}, {x - 12.f, b, h + 1.2f}, {x - 12.f, mid, peak}, {x + out + .7f, mid, peak}, d.roof);

	if(w.by == rule::crown) {
		p.block(box(x, f.y0 - .6f, x + .9f, f.y1 + .6f), h - 1.6f, h - 1.2f, gold, gold);
		crown(p, x + out - .6f, mid, peak, 2.4f);
		for(float y : {f.y0 + 4.f, mid - half - 8.f, mid + half + 8.f, f.y1 - 4.f}) { // gilded trophies along the eaves
			p.block(box(x - 1.f, y - .9f, x + .8f, y + .9f), h, h + 1.6f, d.trim, d.trim);
			p.loft(around(x - .1f, y, 1.2f, 8), h + 1.6f, around(x - .1f, y, .1f, 8), h + 4.8f, gold);
		}
	} else if(w.by == rule::communist) {
		float room = (f.y1 - f.y0) * .5f - half - 3.f, wide = std::min(14.f, room * .42f), high = std::min(14.f, h * .6f);
		for(int32_t i = 0; i < 2; ++i)
			for(float e : {-1.f, 1.f}) {
				float y = mid + e * (half + 3.f + room * (.25f + .5f * float(i)));
				relief(p, face(y) + .1f, y, 5.f, wide, high, i + (e > 0.f));
			}
		p.block(box(x + out + .5f, mid - half, x + out + .9f, mid + half), h - 1.f, h + 1.f, red, red);
		for(float y : {-.5f, -.17f, .17f, .5f})
			banner(p, x + out - .2f, mid + y * 2.f * (half - 4.f), h - 2.f, 9.f, 2.6f, {1.f, 0.f}, red, red, false);
	}
}

void square(pile& p, seat const& s, power const& w, dress const& d) {
	auto const& q = s.square;
	if(q.y - q.x < 8.f || q.w - q.z < 20.f)
		return;
	float mid = (q.z + q.w) * .5f, wide = q.w - q.z;
	uint32_t ground = w.by == rule::fascist ? 0xbcb9b0 : w.by == rule::crown ? 0xc2ae85 : w.by == rule::communist ? 0xb39a86 : 0xbdb3a0;
	p.block(box(q.x, q.z, q.y, q.w), 0.f, .15f, ground, ground);
	if(w.by != rule::elsewhere) { // lines in the paving
		int32_t n = w.by == rule::fascist ? 12 : 6;
		for(int32_t i = 0; i <= n; ++i) {
			float y = q.z + 1.f + float(i) / float(n) * (wide - 2.f);
			p.quad({q.x, y - .25f, .22f}, {q.y, y - .25f, .22f}, {q.y, y + .25f, .22f}, {q.x, y + .25f, .22f}, d.trim);
		}
	}
	auto statue = [&](float x, float y, float size, bool stands) {
		if(!european(s.built) && own_way(w)) { // what stands there in place of a king on a horse
			if(s.built == manner::east_asian) { // an urn for incense between two stone lions
				p.block(box(x - 2.f, y - 2.f, x + 2.f, y + 2.f), 0.f, 1.2f, 0xa69f90, 0xb5ae9f);
				p.loft(around(x, y, 1.f, 10), 1.2f, around(x, y, 1.9f, 10), 3.6f, bronze);
				p.loft(around(x, y, 1.9f, 10), 3.6f, around(x, y, .3f, 10), 5.4f, bronze);
				for(float e : {-6.f, 6.f}) {
					p.block(box(x - 1.6f, y + e - 1.1f, x + 1.6f, y + e + 1.1f), 0.f, 2.f, 0x8f8a80, 0x9d978b);
					p.loft(box(x - 1.3f, y + e - .8f, x + 1.1f, y + e + .8f), 2.f, box(x - .1f, y + e - .6f, x + 1.1f, y + e + .6f), 4.2f, 0xb5ae9f);
					p.block(box(x, y + e - .8f, x + 1.7f, y + e + .8f), 4.f, 5.5f, 0xbfb8a8, 0xbfb8a8);
				}
			} else if(s.built == manner::african) { // a great tree to meet under
				p.loft(around(x, y, 1.3f, 8), 0.f, around(x, y, .8f, 8), 5.f, wood);
				for(auto const& q : {glm::vec3(0.f, 0.f, 5.6f), glm::vec3(2.6f, 1.6f, 4.6f), glm::vec3(-2.2f, -2.2f, 4.8f)}) {
					p.loft(around(x + q.x, y + q.y, 1.6f, 9), q.z - 1.2f, around(x + q.x, y + q.y, 4.6f, 9), q.z + 1.2f, 0x4d6a33);
					p.loft(around(x + q.x, y + q.y, 4.6f, 9), q.z + 1.2f, around(x + q.x, y + q.y, 1.f, 9), q.z + 4.f, 0x5f7d3e);
				}
			} else { // a basin
				p.block(around(x, y, 5.2f, 8), 0.f, .9f, d.trim, d.trim);
				p.lid(around(x, y, 4.5f, 8), 1.f, 0x4f8d93);
				p.loft(around(x, y, .6f, 8), 1.f, around(x, y, 1.7f, 8), 2.6f, d.trim);
				p.lid(around(x, y, 1.6f, 8), 2.65f, 0x7fb6ba);
			}
			return;
		}
		p.block(box(x - 4.5f, y - 2.6f, x + 4.5f, y + 2.6f), 0.f, 1.2f, 0x8f8a80, 0x9d978b);
		p.block(box(x - 3.6f, y - 1.8f, x + 3.6f, y + 1.8f), 1.2f, 6.f, 0xa69f90, 0xb5ae9f);
		if(stands)
			horse(stand{p, x, y, 6.f, 0.f, size}, bronze, bronze, bronze);
	};
	float far_x = q.y - 2.f;

	// somebody else's soldiers are in the town: nobody comes here, and nothing is put up
	if(w.lost || w.by == rule::elsewhere) {
		statue(glm::mix(q.x, q.y, .55f), mid, 2.2f, w.by == rule::crown || w.by == rule::republic || w.by == rule::elsewhere);
		return;
	}
	auto guard_of = [&](glm::vec4 const& r, uint32_t coat, int32_t n) { // two lines with an open way between them
		for(int32_t i = 0; i < n; ++i)
			for(float e : {r.z + 2.f, r.w - 2.f})
				soldier(p, r.x + 2.f + float(i) * (r.y - r.x - 4.f) / float(std::max(1, n - 1)), e, coat);
	};
	auto riders = [&](float x, float y0, float y1, int32_t n, float turn) {
		for(int32_t i = 0; i < n; ++i)
			horse(stand{p, x, glm::mix(y0, y1, (float(i) + .5f) / float(n)), .15f, turn, 1.25f}, i % 5 ? 0x4a3020 : 0xded6c6, w.colour, skin);
	};
	float yard_x = (s.yard.x + s.yard.y) * .5f, yard_mid = (s.yard.z + s.yard.w) * .5f, yard_wide = s.yard.w - s.yard.z;
	bool yard = s.yard.y > s.yard.x && yard_wide > 20.f;

	switch(w.by) {
	case rule::crown: {
		statue(glm::mix(q.x, q.y, .62f), mid, 2.6f, true);
		int32_t n = std::min(w.elections ? 5 : 11, std::max(1, int32_t((wide * .5f - 22.f) / 2.3f))); // the household cavalry, fewer where parliament has its say
		riders(q.x + 8.f, q.z + 4.f, mid - 18.f, n, 0.f);
		riders(q.x + 8.f, mid + 18.f, q.w - 4.f, n, 0.f);
		if(yard) {
			riders(yard_x - 6.f, yard_mid - yard_wide * .3f, yard_mid + yard_wide * .3f, n * 2, 0.f);
			riders(yard_x - 14.f, yard_mid - yard_wide * .3f, yard_mid + yard_wide * .3f, n * 2, 0.f);
		}
		for(float y : {mid - 10.f, mid + 10.f}) { // sentry boxes with gilded tops
			p.block(box(q.x + 9.f, y - .9f, q.x + 10.8f, y + .9f), 0.f, 3.4f, w.colour, w.colour);
			p.loft(box(q.x + 8.8f, y - 1.1f, q.x + 11.f, y + 1.1f), 3.4f, around(q.x + 9.9f, y, .05f, 4, -2.356f), 5.f, gold);
		}
		for(float y = q.z + 1.f; y <= q.w - .9f; y += (wide - 2.f) / std::floor(wide / 3.2f)) { // gilded railings towards the town
			if(std::abs(y - mid) < 7.f)
				continue;
			p.block(box(far_x - .15f, y - .15f, far_x + .15f, y + .15f), 0.f, 3.6f, iron, iron);
			p.loft(around(far_x, y, .45f, 4), 3.6f, around(far_x, y, .03f, 4), 5.f, gold);
		}
		for(float e : {-1.f, 1.f})
			flagpole(p, q.x + 12.f, mid + e * 13.5f, 0.f, 17.f, 7.f, w);
		if(w.elections)
			crowd(p, {q.x, far_x - 2.f, q.z, q.w}, {glm::mix(q.x, q.y, .75f), mid + 20.f}, 70, false);
		break;
	}
	case rule::republic: {
		statue(q.y - 6.f, q.w - 9.f, 2.2f, true); // the old king, moved aside
		for(int32_t i = 0; i < 6; ++i)
			flagpole(p, q.x + 9.f, q.z + 5.f + float(i) * (wide - 10.f) / 5.f, 0.f, 15.f, 7.f, w);
		if(w.elections) {
			float x = q.x + 13.f, y = mid - wide * .16f; // a speaker on a platform, and everyone who wants to listen
			p.block(box(x - 2.5f, y - 3.5f, x + 2.5f, y + 3.5f), 0.f, 1.6f, 0xb48f57, 0xc9a66b);
			p.block(box(x + 1.4f, y - .8f, x + 2.1f, y + .8f), 1.6f, 2.8f, wood, wood);
			person(p, x + .5f, y, 0x24242c, 1.6f);
			crowd(p, {q.x, q.y, q.z, q.w}, {x, y}, 260, false);
			crowd(p, {q.x, q.y, q.z, q.w}, {q.x + 10.f, mid + wide * .22f}, 60, false);
		} else { // ruled without asking anyone
			guard_of(q, 0x3c4a5c, 12);
			for(int32_t i = 0; i < 6; ++i)
				gun(p, far_x - 6.f, mid + (float(i) - 2.5f) * 7.f);
		}
		break;
	}
	case rule::fascist: {
		guard_of(q, 0x2b2b2e, 14); // the rest is kept empty
		for(float e : {q.z + 5.f, q.w - 5.f})
			for(int32_t i = 0; i < 3; ++i) {
				float x = q.x + 9.f + float(i) * (q.y - q.x - 12.f) * .5f;
				p.walls(around(x, e, .3f, 6), 0.f, 21.f, 0xd8d4c8);
				p.block(around(x, e, .8f, 6), 21.f, 22.f, gold, gold);
				banner(p, x, e, 20.f, 5.f, 4.2f, {1.f, 0.f}, 0x17171a, w.colour, true);
				banner(p, x, e, 20.f, 5.f, 4.2f, {-1.f, 0.f}, 0x17171a, w.colour, true);
			}
		if(yard)
			for(int32_t i = 0; i < 14; ++i)
				for(float e : {-1.f, 1.f})
					soldier(p, yard_x - 20.f + float(i) * 3.f, yard_mid + e * yard_wide * .34f, 0x2b2b2e);
		break;
	}
	case rule::communist: {
		float x = q.x + 9.f; // the tribune, with the party's leaders on it
		p.block(box(x - 1.f, mid - 17.f, x + 5.f, mid + 17.f), 0.f, 3.6f, red, 0x8a7a6a);
		p.block(box(x - 1.f, mid - 10.f, x + 2.5f, mid + 10.f), 3.6f, 5.4f, red, 0x8a7a6a);
		p.block(box(x + 5.f, mid - 17.f, x + 5.2f, mid + 17.f), 2.9f, 3.3f, gold, gold);
		for(int32_t i = 0; i < 11; ++i)
			person(p, x + .8f, mid - 7.5f + float(i) * 1.5f, i % 3 ? 0x4d4a40 : 0x33353a, 5.4f);
		crowd(p, {q.x + 10.f, q.y, q.z, q.w}, {}, 300, true);
		for(int32_t i = 0; i < 9; ++i)
			red_flag(p, glm::mix(q.x + 10.f, q.y, .5f) + float(i % 3) * 4.5f, q.z + 6.f + float(i) * (wide - 14.f) / 8.f, 0.f, 9.f, 5.f);
		for(int32_t i = 0; i < 4; ++i)
			red_flag(p, x + 1.f, mid + (i < 2 ? -1.f : 1.f) * (20.f + float(i % 2) * (wide * .5f - 21.f)) - 2.f, 0.f, 11.f, 5.f);
		if(yard)
			for(int32_t i = 0; i < 8; ++i)
				red_flag(p, yard_x, yard_mid + (float(i) - 3.5f) * yard_wide * .1f, 0.f, 13.f, 7.f);
		break;
	}
	default: break;
	}
}

} // namespace

rule rule_of(std::string_view flag_type, bool capital) {
	if(!capital)
		return rule::elsewhere;
	for(auto const& [word, by] : {std::pair<std::string_view, rule>{"monarch", rule::crown}, {"communis", rule::communist}, {"fascis", rule::fascist}}) {
		if(flag_type.find(word) != std::string_view::npos)
			return by;
	}
	return rule::republic;
}

flag_picture shrink_flag(uint8_t const* rgba, int32_t w, int32_t h) {
	flag_picture f;
	f.known = true;
	for(int32_t y = 0; y < f.h; ++y)
		for(int32_t x = 0; x < f.w; ++x) {
			uint32_t sum[3] = {0, 0, 0}, n = 0;
			for(int32_t j = y * h / f.h; j < (y + 1) * h / f.h; ++j)
				for(int32_t i = x * w / f.w; i < (x + 1) * w / f.w; ++i, ++n)
					for(int32_t k = 0; k < 3; ++k)
						sum[k] += rgba[(size_t(j) * size_t(w) + size_t(i)) * 4 + size_t(k)];
			n = std::max(n, 1u);
			f.colours[size_t(y * f.w + x)] = (sum[0] / n) << 16 | (sum[1] / n) << 8 | (sum[2] / n);
		}
	return f;
}

seat town_palace(float x, float y, float turn, manner built) {
	seat s;
	s.x = x;
	s.y = y;
	s.turn = turn;
	s.built = built;
	s.wings = {{-20.f, -37.f, 0.f, 37.f, 17.f}, {-57.f, -37.f, -20.f, -21.f, 14.f}, {-57.f, 21.f, -20.f, 37.f, 14.f}};
	s.tower = {-10.f, 0.f, 5.5f, 52.f};
	s.square = {2.f, 42.f, -38.f, 38.f};
	return s;
}

pile seat_model(seat const& s, power const& given) {
	pile p;
	if(!s.stands())
		return p;
	auto const& w = given;
	auto d = dress_of(w, s.built);
	for(auto const& q : s.wings) {
		auto r = box(q.x0, q.y0, q.x1, q.y1);
		auto wider = [&](float by) { return box(q.x0 - by, q.y0 - by, q.x1 + by, q.y1 + by); };
		float h = q.height, low = std::min(q.x1 - q.x0, q.y1 - q.y0) * .5f;
		p.walls(r, 0.f, h, d.wall, windows(4.4f, h));
		p.walls(wider(.35f), 0.f, 2.2f, d.foot);
		p.lid(wider(.35f), 2.2f, d.foot);
		p.block(wider(.9f), h - 1.2f, h, d.trim, d.trim);
		if(s.built == manner::east_asian && w.by != rule::fascist) {
			swept_roof(p, q.x0, q.y0, q.x1, q.y1, h, low * .75f, 2.6f, d.roof, w.by == rule::crown ? gold : d.trim);
		} else if(d.flat) {
			p.block(wider(.3f), h, h + 2.2f, d.wall, d.roof);
		} else { // a steep slope and then a shallow one
			float in = std::min(4.f, low * .4f), last = low * .96f;
			p.loft(wider(1.f), h, wider(-in), h + 5.f, d.roof);
			p.loft(wider(-in), h + 5.f, wider(-last), h + 7.5f, d.roof);
			p.lid(wider(-last), h + 7.5f, d.roof);
		}
	}
	front(p, s, w, d);
	if(s.tower.z > 0.f)
		tower(p, s, w, d);
	square(p, s, w, d);

	// the flag of whoever holds the town, towards the square and the yard
	auto const& f = s.wings[0];
	float ridge = f.height + (!d.flat ? 7.5f : own_way(w) ? 2.f : 4.5f), x = (f.x0 + f.x1) * .5f, mid = (f.y0 + f.y1) * .5f;
	if(w.by == rule::elsewhere)
		flagpole(p, x, mid + (s.tower.z > 0.f ? s.tower.z + 8.f : 0.f), ridge, 11.f, 8.f, w);
	else
		for(float y : {glm::mix(f.y0, f.y1, .14f), glm::mix(f.y0, f.y1, .86f)})
			flagpole(p, x, y, ridge, 13.f, 10.f, w);
	return p;
}

} // namespace city_view
