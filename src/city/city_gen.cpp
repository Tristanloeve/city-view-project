#include "city_gen.hpp"
#include "city_size.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <thread>
#include <utility>

namespace city_gen {

namespace {

constexpr float pi = 3.14159265f;
constexpr float half_size = 3400.f;     // the detailed ground, as the renderer expects it
constexpr float far_half = 10000.f;     // the coarse ground around it
constexpr float town_radius = city_size::edge; // nothing is built further out than this
constexpr int16_t always = 1700, never = 9999;
constexpr int16_t last_year = 1985;     // the ground shader ignores years from 1990 on

// ---------- chance ----------

uint32_t scramble(uint32_t h) {
	h ^= h >> 16;
	h *= 0x7feb352du;
	h ^= h >> 15;
	h *= 0x846ca68bu;
	h ^= h >> 16;
	return h;
}

struct dice { // the standard distributions differ between compilers, this doesn't
	uint32_t s;
	explicit dice(uint32_t seed) : s(scramble(seed + 0x9e3779b9u)) { }
	uint32_t next() {
		s += 0x9e3779b9u;
		return scramble(s);
	}
	float unit() {
		return float(next() >> 8) / 16777216.f;
	}
	float in(float a, float b) {
		return a + (b - a) * unit();
	}
	bool chance(float p) {
		return unit() < p;
	}
	int32_t pick(int32_t n) {
		return int32_t(next() % uint32_t(n));
	}
};

float cell_value(int32_t x, int32_t y, uint32_t seed) {
	return float(scramble(uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^ seed) >> 8) / 16777216.f;
}

float mix(float a, float b, float k) {
	return a + (b - a) * k;
}

float ramp(float a, float b, float v) {
	float t = std::clamp((v - a) / (b - a), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

float noise(float x, float y, uint32_t seed) { // -1 to 1
	float fx = std::floor(x), fy = std::floor(y);
	int32_t ix = int32_t(fx), iy = int32_t(fy);
	float u = x - fx, v = y - fy;
	u = u * u * (3.f - 2.f * u);
	v = v * v * (3.f - 2.f * v);
	float low = mix(cell_value(ix, iy, seed), cell_value(ix + 1, iy, seed), u);
	float high = mix(cell_value(ix, iy + 1, seed), cell_value(ix + 1, iy + 1, seed), u);
	return mix(low, high, v) * 2.f - 1.f;
}

// ---------- shapes ----------

struct vec { // metres, x east and y north
	float x = 0.f, y = 0.f;
};
vec operator+(vec a, vec b) { return {a.x + b.x, a.y + b.y}; }
vec operator-(vec a, vec b) { return {a.x - b.x, a.y - b.y}; }
vec operator*(vec a, float k) { return {a.x * k, a.y * k}; }
float dot(vec a, vec b) { return a.x * b.x + a.y * b.y; }
float cross(vec a, vec b) { return a.x * b.y - a.y * b.x; }
float length(vec a) { return std::sqrt(dot(a, a)); }
vec left_of(vec a) { return {-a.y, a.x}; }
vec unit(vec a) { return a * (1.f / std::max(1e-6f, length(a))); }
vec between(vec a, vec b, float k) { return a + (b - a) * k; }
vec turned(vec a, float angle) {
	float c = std::cos(angle), s = std::sin(angle);
	return {a.x * c - a.y * s, a.x * s + a.y * c};
}

float to_segment(vec p, vec a, vec b) {
	vec d = b - a;
	float k = std::clamp(dot(p - a, d) / std::max(1e-6f, dot(d, d)), 0.f, 1.f);
	return length(p - (a + d * k));
}

struct corner {
	vec p;
	float half = 0.f; // half the width of the street along the edge that starts here
};
using shape = std::vector<corner>; // convex, counter-clockwise

float area_of(shape const& s) {
	float a = 0.f;
	for(size_t i = 0; i < s.size(); ++i)
		a += cross(s[i].p, s[(i + 1) % s.size()].p);
	return a * .5f;
}

vec middle_of(shape const& s) {
	vec m;
	for(auto const& c : s)
		m = m + c.p;
	return m * (1.f / float(std::max<size_t>(1, s.size())));
}

// Keeps the part where dot(p, n) >= d. The fresh edge gets a street of the given half width.
shape clip(shape const& s, vec n, float d, float half) {
	shape r;
	for(size_t i = 0; i < s.size(); ++i) {
		auto const& a = s[i];
		auto const& b = s[(i + 1) % s.size()];
		float da = dot(a.p, n) - d, db = dot(b.p, n) - d;
		if(da >= 0.f)
			r.push_back(a);
		if((da >= 0.f) != (db >= 0.f))
			r.push_back(corner{between(a.p, b.p, da / (da - db)), da >= 0.f ? half : a.half});
	}
	return r;
}

shape without_streets(shape const& s) {
	shape r = s;
	for(size_t i = 0; i < s.size() && r.size() > 2; ++i) {
		vec n = left_of(unit(s[(i + 1) % s.size()].p - s[i].p));
		r = clip(r, n, dot(s[i].p, n) + s[i].half, 0.f);
	}
	// edges too short to hold anything only make trouble later
	shape t;
	for(size_t i = 0; i < r.size(); ++i)
		if(length(r[(i + 1) % r.size()].p - r[i].p) > .5f)
			t.push_back(r[i]);
	return t;
}

// ---------- colours ----------

struct rgb {
	uint8_t r = 0, g = 0, b = 0;
};

constexpr rgb hex(uint32_t v) {
	return rgb{uint8_t((v >> 16) & 255), uint8_t((v >> 8) & 255), uint8_t(v & 255)};
}

rgb blend(rgb a, rgb b, float k) {
	auto f = [k](uint8_t u, uint8_t v) { return uint8_t(std::clamp(mix(float(u), float(v), k) + .5f, 0.f, 255.f)); };
	return rgb{f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}

rgb scaled(rgb a, float k) {
	auto f = [k](uint8_t u) { return uint8_t(std::clamp(float(u) * k + .5f, 0.f, 255.f)); };
	return rgb{f(a.r), f(a.g), f(a.b)};
}

// the vertex colours of a town file are linear
rgb linear(rgb a) {
	auto f = [](uint8_t u) {
		float x = float(u) / 255.f;
		return uint8_t(255.f * (x < .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f)) + .5f);
	};
	return rgb{f(a.r), f(a.g), f(a.b)};
}

struct look_of { // how people build here
	std::array<rgb, 6> wall;
	std::array<rgb, 4> roof;
	rgb paving, street;
	bool flat;        // flat roofs
	bool grid;        // a planned chequerboard rather than roads meeting at a market
	bool stone_walls; // a stone wall with towers rather than ramparts and a moat
	float apart;      // chance that a house stands alone in its yard
	float pitch;      // height of the roof against the depth of the house
	float crooked;    // how far streets stray from the straight line
};

look_of look_for(style s) {
	switch(s) {
	case style::southern:
		return {{hex(0xe6d3ac), hex(0xdcbd8c), hex(0xd9a77c), hex(0xefe4cb), hex(0xcfa882), hex(0xe2c79d)}, {hex(0xb9684c), hex(0xc27a58), hex(0xa65a43), hex(0xc98563)}, hex(0xd3c19c), hex(0xb7a482), false, false, false, .08f, .26f, .16f};
	case style::arab:
		return {{hex(0xd9be92), hex(0xe3cda4), hex(0xcbab7c), hex(0xeee3cc), hex(0xd2b48a), hex(0xc39f72)}, {hex(0xcdb389), hex(0xbfa377), hex(0xd8c29b), hex(0xb89a70)}, hex(0xcfb78c), hex(0xc0a679), true, false, true, .05f, 0.f, .3f};
	case style::east_asian:
		return {{hex(0xcfc6b4), hex(0xb8a88e), hex(0x8a6a4c), hex(0xddd5c4), hex(0xa2533f), hex(0xc4b59a)}, {hex(0x5f625f), hex(0x6b6e69), hex(0x555856), hex(0x74736a)}, hex(0xc8b894), hex(0xb09c7a), false, true, true, .2f, .42f, .03f};
	case style::indian:
		return {{hex(0xe0c79a), hex(0xd6a878), hex(0xc98a66), hex(0xeadfc6), hex(0xd8b98c), hex(0xb9795a)}, {hex(0xc4a57a), hex(0xb08a62), hex(0xa8644a), hex(0xd0b68c)}, hex(0xcbb088), hex(0xb5986e), true, false, true, .15f, 0.f, .26f};
	case style::african:
		return {{hex(0xc09a6c), hex(0xad8257), hex(0xcfae80), hex(0xb58d62), hex(0xd8c19a), hex(0xa57850)}, {hex(0x97825a), hex(0x8b774f), hex(0xa38d63), hex(0x8a7048)}, hex(0xc6a67a), hex(0xb08d62), false, false, true, .85f, .5f, .3f};
	case style::new_world:
		return {{hex(0xe4dcc8), hex(0x9a5a48), hex(0xcdbf9f), hex(0x8c5443), hex(0xd8cfba), hex(0xa9b09a)}, {hex(0x6b6764), hex(0x7d6a58), hex(0x62605f), hex(0x8b6a52)}, hex(0xcdbf9e), hex(0xb0a181), false, true, false, .5f, .4f, .01f};
	case style::northern:
	default:
		return {{hex(0xd9b069), hex(0xe3cb98), hex(0xc98b66), hex(0xd9cfb8), hex(0x96594a), hex(0xa26c53)}, {hex(0xb9684c), hex(0xa65a43), hex(0x62605f), hex(0xad6650)}, hex(0xcfc0a0), hex(0xada086), false, false, false, .1f, .45f, .12f};
	}
}

struct soil_of {
	std::array<rgb, 5> field;
	rgb wild_low, wild_high;
	float tilled; // share of the land that is farmed
	float trees;  // chance of a tree on wild land
};

soil_of soil_for(ground g) {
	switch(g) {
	case ground::forest:
		return {{hex(0x86994f), hex(0xb9b065), hex(0x98a657), hex(0x7b8f49), hex(0xa89a5c)}, hex(0x53703a), hex(0x748f4b), .42f, .95f};
	case ground::dry:
		return {{hex(0xc4ab66), hex(0xb0a35c), hex(0xcdb678), hex(0xa39a56), hex(0xb99a62)}, hex(0xab9c5c), hex(0xc2b072), .5f, .14f};
	case ground::desert:
		return {{hex(0xa9a25f), hex(0xbfa96c), hex(0x98995a), hex(0xc9b078), hex(0xb5a468)}, hex(0xcfae78), hex(0xe0c592), .1f, .03f};
	case ground::arctic:
		return {{hex(0xd6d8d0), hex(0xc9ccc2), hex(0xe2e3dc), hex(0xbfc3b6), hex(0xd0d0c4)}, hex(0xcfd2c8), hex(0xeaebe5), .2f, .4f};
	case ground::jungle:
		return {{hex(0x7f9a48), hex(0x93a652), hex(0x6d8b40), hex(0xa6a658), hex(0x86a04a)}, hex(0x3f6230), hex(0x5d7f3c), .34f, 1.f};
	case ground::marsh:
		return {{hex(0x8c9a58), hex(0x9ba463), hex(0x7f8f50), hex(0xa9a569), hex(0x889656)}, hex(0x6d7f4a), hex(0x8b9a5c), .4f, .3f};
	case ground::fields:
	default:
		return {{hex(0xc8b36a), hex(0x93a557), hex(0xb7a061), hex(0x7f9650), hex(0xd1bf7e)}, hex(0x7f9650), hex(0xa0b163), .82f, .3f};
	}
}

constexpr rgb deep = hex(0x46686c), shallow = hex(0x54828a);

// ---------- growth ----------

float year_at(float reach) { // the town needs this many people before it gets this far out
	return year_of(city_size::people_at(reach));
}

float overgrown_at(float reach) { // the same for what has to give way, which is nothing where the town never gets
	return reach > city_size::widest ? 9999.f : year_at(reach);
}

int16_t as_year(float y) {
	return int16_t(std::clamp(y, 1740.f, float(last_year)));
}

// ---------- the town file ----------

struct vertex {
	int16_t at[4];
	int16_t life[4];
	int8_t normal[4];
	uint8_t colour[4];
	uint8_t info[4];
};
static_assert(sizeof(vertex) == 28);

struct life_span {
	int16_t from = always, to = never, when = 0; // when: 1 only without city walls, 2 only with them
};

struct windows {
	float storey = 0.f;  // metres, 0 = a blank wall
	int32_t kind = 0;    // 1 houses, 2 works
	uint32_t seed = 0;
	float top = 0.f;
};

struct point {
	vec p;
	float z = 0.f;
};

struct heap { // everything inside one square kilometre
	vec middle;
	std::vector<vertex> v;
	std::vector<uint32_t> ix;
	life_span life;
	float base = 0.f, lift = 0.f;                // height of the ground below, and of a terrace in between
	city_land::relief const* drape = nullptr;    // set for walls that follow the ground instead

	void push(point const& q, float nx, float ny, float nz, rgb c, std::array<uint8_t, 4> const& f) {
		auto at = [](float m) { return int16_t(std::clamp(std::round(m * 20.f), -32760.f, 32760.f)); };
		auto dir = [](float m) { return int8_t(std::clamp(m * 127.f, -127.f, 127.f)); };
		v.push_back(vertex{{at(q.p.x - middle.x), at(q.z + lift), at(middle.y - q.p.y), at(drape ? drape->at(q.p.x, q.p.y) : base)}, {life.from, life.to, life.when, 0}, {dir(nx), dir(nz), dir(-ny), 0}, {c.r, c.g, c.b, 255}, {f[0], f[1], f[2], f[3]}});
	}
	void quad(point const& a, point const& b, point const& c, point const& d, rgb colour, windows const& w = {}) {
		float ux = b.p.x - a.p.x, uy = b.p.y - a.p.y, uz = b.z - a.z, vx = d.p.x - a.p.x, vy = d.p.y - a.p.y, vz = d.z - a.z;
		float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, l = 1.f / std::max(1e-6f, std::sqrt(nx * nx + ny * ny + nz * nz));
		std::array<uint8_t, 4> f{uint8_t(std::clamp(w.storey * 10.f, 0.f, 255.f)), uint8_t(w.kind), uint8_t(w.seed & 255), uint8_t(std::clamp(w.top * 2.f, 0.f, 255.f))};
		auto s = uint32_t(v.size());
		rgb lc = linear(colour);
		for(auto const* q : {&a, &b, &c, &d})
			push(*q, nx * l, ny * l, nz * l, lc, f);
		for(uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
			ix.push_back(s + i);
	}
	void sides(std::vector<vec> const& low, float z0, std::vector<vec> const& high, float z1, rgb colour, windows const& w = {}) {
		for(size_t i = 0, n = low.size(); i < n; ++i) {
			size_t j = (i + 1) % n;
			quad({low[i], z0}, {low[j], z0}, {high[j], z1}, {high[i], z1}, colour, w);
		}
	}
	void lid(std::vector<vec> const& r, float z, rgb colour) { // convex only
		auto s = uint32_t(v.size());
		rgb lc = linear(colour);
		for(auto p : r)
			push({p, z}, 0.f, 0.f, 1.f, lc, {0, 0, 0, 0});
		for(uint32_t i = 2; i < uint32_t(r.size()); ++i)
			for(uint32_t k : {0u, i - 1, i})
				ix.push_back(s + k);
	}
	void box(std::vector<vec> const& r, float z0, float z1, rgb wall, rgb roof, windows const& w = {}) {
		sides(r, z0, r, z1, wall, w);
		lid(r, z1, roof);
	}
	// four corners, the ridge runs along the first edge
	void gable(std::array<vec, 4> const& r, float eave, float rise, rgb wall, rgb roof, windows const& w) {
		sides({r[0], r[1], r[2], r[3]}, 0.f, {r[0], r[1], r[2], r[3]}, eave, wall, w);
		point p{between(r[1], r[2], .5f), eave + rise}, q{between(r[3], r[0], .5f), eave + rise};
		quad({r[0], eave}, {r[1], eave}, p, q, roof);
		quad({r[2], eave}, {r[3], eave}, q, p, roof);
		quad({r[1], eave}, {r[2], eave}, p, p, wall);
		quad({r[3], eave}, {r[0], eave}, q, q, wall);
	}
};

std::vector<vec> circle(vec c, float r, int32_t n, float turn = 0.f) {
	std::vector<vec> o;
	for(int32_t i = 0; i < n; ++i) {
		float a = turn + float(i) / float(n) * 2.f * pi;
		o.push_back(c + vec{std::cos(a), std::sin(a)} * r);
	}
	return o;
}

struct frame { // a place to build, turned to face its street
	vec at;
	float turn = 0.f;
	vec operator()(float u, float v) const {
		return at + turned({u, v}, turn);
	}
	std::array<vec, 4> plot(float u0, float v0, float u1, float v1) const {
		return {(*this)(u0, v0), (*this)(u1, v0), (*this)(u1, v1), (*this)(u0, v1)};
	}
};

std::vector<vec> ring(std::array<vec, 4> const& a) {
	return {a.begin(), a.end()};
}

void dome(heap& h, vec c, float r, float z, rgb colour) {
	float r0 = r, z0 = z;
	for(int32_t i = 1; i <= 5; ++i) {
		float a = float(i) / 5.f * 1.5f, r1 = r * std::cos(a), z1 = z + r * 1.1f * std::sin(a);
		h.sides(circle(c, r0, 14), z0, circle(c, r1, 14), z1, colour);
		r0 = r1;
		z0 = z1;
	}
	h.sides(circle(c, .25f, 5), z0 - .2f, circle(c, .08f, 5), z0 + r * .35f, hex(0xd9a93a));
}

void holy_place(heap& h, faith kind, frame const& f, float size, rgb wall, rgb roof, uint32_t seed) {
	auto m = [&](float v) { return v * size; };
	switch(kind) {
	case faith::church: {
		h.gable(f.plot(m(-14.f), m(-6.5f), m(18.f), m(6.5f)), m(11.f), m(7.f), wall, roof, {m(9.f), 1, seed, m(10.f)});
		h.gable(f.plot(m(6.f), m(-11.f), m(13.f), m(11.f)), m(8.f), m(4.f), wall, roof, {m(7.f), 1, seed + 1, m(7.f)});
		auto t = ring(f.plot(m(-22.f), m(-4.f), m(-14.f), m(4.f)));
		h.sides(t, 0.f, t, m(27.f), wall, {m(8.f), 1, seed + 2, m(26.f)});
		h.sides(ring(f.plot(m(-22.6f), m(-4.6f), m(-13.4f), m(4.6f))), m(27.f), circle(f(m(-18.f), 0.f), .1f, 4, f.turn + pi * 1.25f), m(50.f), hex(0x5f6f66));
		break;
	}
	case faith::mosque: {
		rgb pale = blend(wall, hex(0xf2ead8), .6f);
		h.box(ring(f.plot(m(-15.f), m(-15.f), m(15.f), m(15.f))), 0.f, m(10.f), pale, scaled(pale, .93f), {m(5.f), 1, seed, m(9.f)});
		h.box(circle(f(0.f, 0.f), m(10.5f), 14), m(10.f), m(13.5f), pale, pale);
		dome(h, f(0.f, 0.f), m(10.f), m(13.5f), hex(0x8fa79a));
		for(float u : {-15.f, 15.f}) {
			vec c = f(m(u), m(-15.f));
			h.sides(circle(c, m(1.7f), 8), 0.f, circle(c, m(1.3f), 8), m(30.f), pale);
			h.box(circle(c, m(2.3f), 8), m(30.f), m(31.2f), pale, pale);
			h.sides(circle(c, m(1.2f), 8), m(31.2f), circle(c, .1f, 8), m(40.f), hex(0x6f8a80));
		}
		break;
	}
	case faith::temple: { // a stepped tower over the shrine, a hall in front of it
		rgb stone = blend(wall, hex(0xc9a06c), .5f);
		float z = m(6.f), r = 9.f;
		h.box(ring(f.plot(m(-11.f), m(-11.f), m(26.f), m(11.f))), 0.f, m(2.f), scaled(stone, .85f), scaled(stone, .95f));
		h.box(ring(f.plot(m(10.f), m(-7.f), m(23.f), m(7.f))), m(2.f), m(8.f), stone, scaled(stone, .9f));
		h.sides(ring(f.plot(m(-r), m(-r), m(r), m(r))), m(2.f), ring(f.plot(m(-r), m(-r), m(r), m(r))), z, stone);
		for(int32_t i = 0; i < 7; ++i) {
			float r1 = r * .83f, z1 = z + m(4.2f - float(i) * .28f);
			h.sides(ring(f.plot(m(-r), m(-r), m(r), m(r))), z, ring(f.plot(m(-r1), m(-r1), m(r1), m(r1))), z1, scaled(stone, i % 2 ? .86f : 1.f));
			r = r1;
			z = z1;
		}
		h.sides(circle(f(0.f, 0.f), m(r), 8), z, circle(f(0.f, 0.f), .1f, 8), z + m(3.f), hex(0xd9a93a));
		break;
	}
	case faith::pagoda: {
		rgb red = hex(0x9a4636), tile = hex(0x565a57);
		h.box(ring(f.plot(m(-13.f), m(-13.f), m(13.f), m(13.f))), 0.f, m(1.5f), hex(0xb9b09c), hex(0xc4bba6));
		float z = m(1.5f);
		for(int32_t i = 0; i < 5; ++i) {
			float r = 7.5f - float(i) * 1.05f, e = r + 2.6f;
			auto wallring = ring(f.plot(m(-r), m(-r), m(r), m(r)));
			h.sides(wallring, z, wallring, z + m(4.2f), red);
			h.sides(ring(f.plot(m(-e), m(-e), m(e), m(e))), z + m(3.7f), ring(f.plot(m(-r * .8f), m(-r * .8f), m(r * .8f), m(r * .8f))), z + m(5.4f), tile);
			z += m(5.2f);
		}
		h.sides(circle(f(0.f, 0.f), m(.5f), 6), z, circle(f(0.f, 0.f), .08f, 6), z + m(7.f), hex(0xd9a93a));
		break;
	}
	case faith::none:
	default: // the hall where people meet
		h.gable(f.plot(m(-13.f), m(-6.f), m(13.f), m(6.f)), m(4.5f), m(6.f), wall, roof, {});
		break;
	}
}

// The castle on its hill, about 80 metres across, in the manner of the people who live below
void castle(heap& h, style who, frame const& f, rgb wall, rgb roof, uint32_t seed) {
	rgb stone = blend(wall, hex(0xa39a88), .65f);
	bool flat = who == style::arab || who == style::indian || who == style::african, tiled = who == style::east_asian;
	std::vector<vec> edge;
	for(vec q : {vec{38.f, -12.f}, vec{34.f, 18.f}, vec{8.f, 31.f}, vec{-24.f, 27.f}, vec{-39.f, 4.f}, vec{-28.f, -25.f}, vec{8.f, -31.f}})
		edge.push_back(f(q.x, q.y));
	for(size_t i = 0; i < edge.size(); ++i) {
		vec a = edge[i], b = edge[(i + 1) % edge.size()], in = left_of(unit(b - a)) * 2.6f;
		h.box({a, b, b + in, a + in}, 0.f, 8.5f, stone, scaled(stone, .9f));
		auto round = circle(a, 4.6f, flat || tiled ? 4 : 10, f.turn + pi * .25f);
		h.box(round, 0.f, 13.f, scaled(stone, .96f), scaled(stone, .86f));
		if(!flat)
			h.sides(circle(a, 5.4f, tiled ? 4 : 10, f.turn + pi * .25f), 13.f, circle(a, .1f, tiled ? 4 : 10, f.turn + pi * .25f), tiled ? 17.f : 21.f, roof);
	}
	if(tiled) { // a tower of white storeys, each with its own roof
		h.sides(ring(f.plot(-13.f, -11.f, 13.f, 11.f)), 0.f, ring(f.plot(-10.5f, -8.5f, 10.5f, 8.5f)), 8.f, scaled(stone, .85f));
		float z = 8.f;
		for(int32_t i = 0; i < 4; ++i) {
			float x = 10.f - float(i) * 1.9f, y = 8.f - float(i) * 1.5f;
			auto r = ring(f.plot(-x, -y, x, y));
			h.sides(r, z, r, z + 5.2f, hex(0xe9e4d6), {4.4f, 1, seed + uint32_t(i), z + 4.5f});
			h.sides(ring(f.plot(-x - 2.4f, -y - 2.4f, x + 2.4f, y + 2.4f)), z + 4.6f, ring(f.plot(-x * .72f, -y * .72f, x * .72f, y * .72f)), z + (i == 3 ? 10.f : 7.f), roof);
			z += 6.f;
		}
		h.gable(f.plot(-30.f, 10.f, -12.f, 19.f), 5.f, 4.f, hex(0xe9e4d6), roof, {4.f, 1, seed + 9, 5.f});
		return;
	}
	if(flat) { // courts and square towers behind high walls
		rgb pale = blend(wall, hex(0xe8d6b0), .4f);
		h.box(ring(f.plot(-22.f, -14.f, 12.f, 14.f)), 0.f, 14.f, pale, scaled(pale, .9f), {4.5f, 1, seed, 13.f});
		h.box(ring(f.plot(-16.f, -8.f, 2.f, 8.f)), 14.f, 20.f, scaled(pale, 1.04f), scaled(pale, .92f), {4.5f, 1, seed + 1, 19.f});
		for(float u : {-22.f, 12.f})
			for(float v : {-14.f, 14.f})
				h.box(ring(f.plot(u - 3.5f, v - 3.5f, u + 3.5f, v + 3.5f)), 0.f, 21.f, scaled(pale, .95f), scaled(pale, .85f));
		if(who != style::african)
			dome(h, f(-7.f, 0.f), 6.f, 20.f, hex(0xcfc3a6));
		return;
	}
	auto keep = ring(f.plot(-20.f, -7.f, -6.f, 7.f));
	h.sides(keep, 0.f, keep, 31.f, stone, {7.f, 1, seed, 29.f});
	h.sides(ring(f.plot(-21.f, -8.f, -5.f, 8.f)), 31.f, circle(f(-13.f, 0.f), .1f, 4, f.turn + pi * 1.25f), who == style::southern ? 36.f : 45.f, roof);
	h.gable(f.plot(-6.f, 8.f, 24.f, 20.f), 11.f, 6.f, wall, roof, {4.f, 1, seed + 1, 11.f});
	h.gable(f.plot(0.f, -22.f, 22.f, -12.f), 9.f, 5.f, wall, roof, {4.f, 1, seed + 2, 9.f});
}

// ---------- pictures ----------

struct canvas {
	int32_t n;
	float half;
	std::vector<uint8_t>& px;

	canvas(picture& p, int32_t size, float half_width) : n(size), half(half_width), px(p.rgba) {
		p.size = size;
		p.rgba.assign(size_t(size) * size_t(size) * 4, 255);
	}
	vec where(int32_t x, int32_t y) const {
		float s = 2.f * half / float(n);
		return {(float(x) + .5f) * s - half, half - (float(y) + .5f) * s};
	}
	uint8_t* at(int32_t x, int32_t y) {
		return &px[(size_t(y) * size_t(n) + size_t(x)) * 4];
	}
	void set(int32_t x, int32_t y, rgb c) {
		auto* p = at(x, y);
		p[0] = c.r;
		p[1] = c.g;
		p[2] = c.b;
	}
	rgb get(int32_t x, int32_t y) {
		auto* p = at(x, y);
		return {p[0], p[1], p[2]};
	}
	template<typename F>
	void box(vec lo, vec hi, F&& f) { // every pixel in a box, in metres
		float s = float(n) / (2.f * half);
		int32_t x0 = std::max(0, int32_t((lo.x + half) * s) - 1), x1 = std::min(n - 1, int32_t((hi.x + half) * s) + 1);
		int32_t y0 = std::max(0, int32_t((half - hi.y) * s) - 1), y1 = std::min(n - 1, int32_t((half - lo.y) * s) + 1);
		for(int32_t y = y0; y <= y1; ++y)
			for(int32_t x = x0; x <= x1; ++x)
				f(x, y, where(x, y));
	}
	template<typename F>
	void all(F const& f) { // every pixel, a band of rows for each thread
		auto hands = int32_t(std::clamp(std::thread::hardware_concurrency(), 1u, 8u));
		std::vector<std::thread> crew;
		for(int32_t k = 0; k < hands; ++k)
			crew.emplace_back([this, k, hands, &f]() {
				for(int32_t y = n * k / hands; y < n * (k + 1) / hands; ++y)
					for(int32_t x = 0; x < n; ++x)
						f(x, y, where(x, y));
			});
		for(auto& t : crew)
			t.join();
	}
	template<typename F>
	void stroke(vec a, vec b, float half_width, rgb c, F&& allowed) {
		float soft = 2.f * half / float(n);
		vec pad{half_width + soft, half_width + soft};
		box(vec{std::min(a.x, b.x), std::min(a.y, b.y)} - pad, vec{std::max(a.x, b.x), std::max(a.y, b.y)} + pad, [&](int32_t x, int32_t y, vec p) {
			float k = std::clamp((half_width - to_segment(p, a, b)) / soft + .5f, 0.f, 1.f);
			if(k > 0.f && allowed(p))
				set(x, y, blend(get(x, y), c, k));
		});
	}
	template<typename F>
	void fill(shape const& s, F&& f) {
		if(s.size() < 3)
			return;
		vec lo = s[0].p, hi = s[0].p;
		for(auto const& c : s) {
			lo = {std::min(lo.x, c.p.x), std::min(lo.y, c.p.y)};
			hi = {std::max(hi.x, c.p.x), std::max(hi.y, c.p.y)};
		}
		box(lo, hi, [&](int32_t x, int32_t y, vec p) {
			for(size_t i = 0; i < s.size(); ++i)
				if(cross(s[(i + 1) % s.size()].p - s[i].p, p - s[i].p) < 0.f)
					return;
			f(x, y, p);
		});
	}
};

// ---------- the town ----------

struct street {
	vec a, b;
	float half;
};

enum class use : uint8_t { houses, park, holy };

struct block {
	shape outline; // to the middle of the streets around it
	float year;
	use as;
};

struct builder {
	site const s;
	look_of look;
	soil_of const soil;
	dice d;
	uint32_t const seed;

	vec sea_dir, along; // out to sea, and along the shore
	float shore = 0.f, river_at = 0.f, river_half = 0.f, side_of_river = 1.f;
	form const kind;
	vec axis{1.f, 0.f};      // the long way of the town
	float longer = 1.f;      // how much longer and narrower than a round town
	bool squarish = false;
	float pull = .24f, pull_width = 170.f; // how eagerly people build along the roads
	struct core { // where the town starts to grow, and how large it is by then
		vec at;
		float when = 0.f;
	};
	std::vector<core> cores{{}};
	float knoll_high = 0.f;
	vec knoll;               // the castle hill
	struct pad { // ground that has to be level
		vec at;
		float flat, high;
	};
	std::vector<pad> pads;
	std::vector<std::vector<float>> grade; // height of each railway, every grade_step metres
	static constexpr float grade_step = 45.f;
	city_land::relief hills;
	float wall_radius = 0.f, wall_turn = 0.f;
	int32_t bastions = 0;
	shape square;
	std::vector<shape> cells;
	std::vector<std::vector<vec>> roads; // the ways out of town
	std::vector<street> streets;
	std::vector<block> blocks;
	std::vector<heap> heaps;
	std::vector<int16_t> trees, earth;
	std::vector<uint32_t> earth_ix;
	plan kept;

	explicit builder(site const& where) : s(where), look(look_for(where.houses)), soil(soil_for(where.soil)), d(where.seed), seed(scramble(where.seed ^ 0x51ed270bu)), kind(form_of(where)) {
		if(s.land >= lie::hilly || kind == form::castle)
			look.stone_walls = true; // ramparts and a moat need level ground
	}

	// ----- lie of the land -----

	float to_sea(vec p) const { // metres of land left before the sea
		if(!s.coast)
			return 1e6f;
		float v = dot(p, along), line = coastline(v), slope = (coastline(v + 15.f) - coastline(v - 15.f)) / 30.f;
		return (line - dot(p, sea_dir)) / std::sqrt(1.f + slope * slope);
	}
	float coastline(float v) const { // how far out the shore lies, v metres along it
		float away = std::abs(v), line = shore + 35.f * noise(v / 210.f, 7.f, seed) + 900.f * noise(v / 4200.f, 11.f, seed) * ramp(1200.f, 5000.f, away);
		if(kind == form::harbour)
			return line + 40.f * noise(v / 850.f, 3.f, seed) + 950.f * ramp(380.f, 1150.f, away); // two heads around a bay
		if(kind == form::cape)
			return line - 1700.f * ramp(330.f, 1500.f, away);
		return line + 110.f * noise(v / 850.f, 3.f, seed);
	}
	float to_river(vec p) const {
		if(!s.river)
			return 1e6f;
		float u = dot(p, sea_dir);
		auto bed = [&](float q) {
			if(kind == form::bend) // comes past on one side and goes around the back
				return river_at - side_of_river * 950.f * (1.f - std::exp(-q * q / (430.f * 430.f))) + 60.f * noise(q / 380.f, 19.f, seed);
			return river_at + 260.f * noise(q / 1300.f, 17.f, seed) + 60.f * noise(q / 380.f, 19.f, seed);
		};
		float slope = (bed(u + 20.f) - bed(u - 20.f)) / 40.f;
		return std::abs(dot(p, along) - bed(u)) / std::sqrt(1.f + slope * slope) - river_half * (1.f + .25f * noise(u / 500.f, 23.f, seed));
	}
	float to_water(vec p) const {
		return std::min(to_sea(p), to_river(p));
	}
	float to_road(vec p) const {
		float m = 1e6f;
		for(auto const& r : roads)
			for(size_t i = 1; i < r.size(); ++i)
				m = std::min(m, to_segment(p, r[i - 1], r[i]));
		return m;
	}

	// ----- outline -----

	float lean(float out) const { // the largest towns fill the ground, so they have to be rounder
		return mix(longer, std::min(longer, 1.1f), ramp(1100.f, 3000.f, out));
	}
	float spread(vec p) const { // distance from the middle, measured in the shape of the town
		float k = lean(length(p)), a = dot(p, axis) / k, b = dot(p, left_of(axis)) * k;
		if(!squarish)
			return std::sqrt(a * a + b * b);
		float m = std::max(std::abs(a), std::abs(b)), n = std::min(std::abs(a), std::abs(b)) / std::max(m, 1e-6f);
		return 1.1f * m * std::pow(1.f + std::pow(n, 6.f), 1.f / 6.f);
	}
	vec stretched(vec p) const { // from a round town to this one
		float k = lean(length(p));
		return axis * (dot(p, axis) * k) + left_of(axis) * (dot(p, left_of(axis)) / k);
	}
	float nearness(vec p) const { // how large the town is when it gets here over open, level ground
		float m = 1e6f;
		for(auto const& c : cores)
			m = std::min(m, spread(p - c.at) + c.when);
		return m;
	}
	float reach(vec p) const { // the same as a builder feels it: short along the roads, long uphill
		float uneven = kind == form::fortress ? .04f : .16f;
		return nearness(p) * (1.f - pull * std::exp(-to_road(p) / pull_width)) * (1.f + uneven * noise(p.x / 620.f, p.y / 620.f, seed + 5)) * (1.f + 1.6f * ramp(.08f, .32f, steep(p)));
	}
	float rim(float a) const { // the wall without its bastions, towards a direction in the world
		vec dir{std::cos(a), std::sin(a)};
		float r = wall_radius / spread(dir);
		if(look.stone_walls && !squarish) // old walls were moved outwards here and there
			r *= 1.f + .2f * noise(dir.x * 1.7f + 9.f, dir.y * 1.7f, seed + 81);
		return r;
	}
	float rim_slant(float a) const { // how fast it moves outwards along the way
		return (rim(a + .02f) - rim(a - .02f)) / (.04f * rim(a));
	}
	vec rim_out(float a) const { // straight out from the wall
		vec dir{std::cos(a), std::sin(a)};
		return unit(dir - left_of(dir) * rim_slant(a));
	}
	float wall_line(float angle) const {
		float t = angle / (2.f * pi) * float(bastions), f = t - std::floor(t), point = 1.f - std::abs(f * 2.f - 1.f);
		return rim(angle + wall_turn) + (look.stone_walls ? 0.f : (kind == form::fortress ? 58.f : 34.f) * ramp(.45f, 1.f, point));
	}
	float past_wall(vec p) const { // metres outside the wall, negative inside
		float b = std::atan2(p.y, p.x), a = b - wall_turn, slant = rim_slant(b);
		return (length(p) - wall_line(a < 0.f ? a + 2.f * pi : a)) / std::sqrt(1.f + slant * slant);
	}

	// ----- hills -----

	float to_rail(vec p) const {
		float m = 1e6f;
		for(auto const& r : kept.rails)
			for(size_t i = 1; i < r.size(); ++i)
				m = std::min(m, to_segment(p, {r[i - 1].x, r[i - 1].y}, {r[i].x, r[i].y}));
		return m;
	}
	// The wide ground has large cells, so everything level has to be larger there
	static float coarse(vec p) {
		return ramp(2300.f, 3300.f, std::max(std::abs(p.x), std::abs(p.y)));
	}
	float swell(vec p) const { // the land as nature made it
		static constexpr float tall[] = {24.f, 50.f, 95.f, 75.f}, calm[] = {.45f, .45f, .5f, .35f};
		auto l = size_t(s.land);
		float r = length(p), edge = std::max(std::abs(p.x), std::abs(p.y));
		float wave = .55f * noise(p.x / 900.f, p.y / 900.f, seed + 71) + .3f * noise(p.x / 410.f, p.y / 410.f, seed + 72) + .15f * noise(p.x / 190.f, p.y / 190.f, seed + 73);
		float h = (s.soil == ground::marsh ? .4f : 1.f) * tall[l] * std::max(0.f, .5f + .8f * wave) * mix(calm[l], 1.f, ramp(250.f, 1500.f, r)) * (1.f + 1.4f * ramp(2200.f, 7000.f, r));
		if(s.land >= lie::hilly) {
			bool high = s.land == lie::mountain;
			float across = kind == form::valley ? std::abs(dot(p, left_of(axis))) : r * .8f;
			float peak = 1.f - std::abs(noise(p.x / 1900.f, p.y / 1900.f, seed + 74)), rough = noise(p.x / 620.f, p.y / 620.f, seed + 75);
			float way = std::min(to_road(p), to_rail(p)) / (high ? 480.f : 400.f); // roads and railways run where the land is low
			h += (high ? 720.f : 170.f) * (high ? ramp(480.f, 3900.f, across) : ramp(900.f, 5200.f, across)) * std::max(0.f, .25f + .75f * peak * peak + .16f * rough) * (1.f - .72f * std::exp(-way * way));
		}
		h *= 1.f - ramp(8300.f, 9800.f, edge);
		float water = to_water(p), dry = mix(50.f, 330.f, coarse(p));
		h *= ramp(dry, dry + 220.f + h * 3.f, water);
		if(knoll_high > 0.f)
			h += knoll_high * (1.f - ramp(48.f, 165.f, length(p - knoll))) * ramp(50.f, 120.f, water);
		return h;
	}
	float shaped(vec p) const { // and as people made it, with level ground for what they build
		float h = swell(p), all = 1.f, sum = h, k = coarse(p);
		auto level = [&](float away, float flat, float high) {
			float share = 1.f - ramp(flat, flat + 70.f + 3.2f * std::abs(h - high), away);
			if(share <= 0.f)
				return;
			share /= 1.0001f - share;
			sum += share * high;
			all += share;
		};
		for(auto const& q : pads)
			level(length(p - q.at), q.flat, q.high);
		for(size_t n = 0; n < grade.size(); ++n) {
			auto const& r = kept.rails[n];
			float best = 1e9f, where = 0.f, along_it = 0.f;
			for(size_t i = 1; i < r.size(); ++i) {
				vec a{r[i - 1].x, r[i - 1].y}, leg = vec{r[i].x, r[i].y} - a;
				float t = std::clamp(dot(p - a, leg) / dot(leg, leg), 0.f, 1.f), away = length(p - (a + leg * t));
				if(away < best) {
					best = away;
					where = along_it + t * length(leg);
				}
				along_it += length(leg);
			}
			float g = where / grade_step;
			auto i = std::min(size_t(g), grade[n].size() - 2);
			level(best, mix(64.f, 330.f, k), mix(grade[n][i], grade[n][i + 1], std::min(1.f, g - float(i))));
		}
		float dry = mix(50.f, 330.f, k);
		return sum / all * ramp(dry, dry + 60.f, to_water(p));
	}
	void lay_ground() { // again when more is known about what has to be level
		using namespace city_land;
		city_land::relief r;
		auto fill = [this](std::vector<float>& out, int32_t n_cells, float half, auto&& skip) {
			out.assign(size_t(n_cells + 1) * size_t(n_cells + 1), 0.f);
			auto hands = int32_t(std::clamp(std::thread::hardware_concurrency(), 1u, 8u));
			std::vector<std::thread> crew;
			for(int32_t k = 0; k < hands; ++k)
				crew.emplace_back([this, k, hands, n_cells, half, &out, &skip]() {
					float step = 2.f * half / float(n_cells);
					for(int32_t j = k; j <= n_cells; j += hands)
						for(int32_t i = 0; i <= n_cells; ++i) {
							vec p{float(i) * step - half, half - float(j) * step};
							if(!skip(p))
								out[size_t(j) * size_t(n_cells + 1) + size_t(i)] = shaped(p);
						}
				});
			for(auto& t : crew)
				t.join();
		};
		fill(r.fine, fine_cells, fine_half, [](vec) { return false; });
		fill(r.wide, wide_cells, wide_half, [](vec p) { return std::max(std::abs(p.x), std::abs(p.y)) < fine_half - 1.f; });
		// where the two meet, the fine ground has to be as straight as the wide ground, or there would be gaps
		constexpr int32_t n = fine_cells;
		auto at = [&](int32_t side, int32_t i) -> float& {
			int32_t x = side == 0 ? 0 : side == 1 ? n : i, y = side == 2 ? 0 : side == 3 ? n : i;
			return r.fine[size_t(y) * size_t(n + 1) + size_t(x)];
		};
		for(int32_t side = 0; side < 4; ++side)
			for(int32_t i = 0; i < n; ++i) {
				int32_t a = i / coarser * coarser;
				if(i == a) { // both must have the very same corner
					int32_t out = (wide_cells - n / coarser) / 2, k = out + i / coarser, last = out + n / coarser;
					int32_t x = side == 0 ? out : side == 1 ? last : k, y = side == 2 ? out : side == 3 ? last : k;
					r.wide[size_t(y) * size_t(wide_cells + 1) + size_t(x)] = at(side, i);
				} else
					at(side, i) = mix(at(side, a), at(side, a + coarser), float(i - a) / float(coarser));
			}
		size_t corner = size_t((wide_cells + n / coarser) / 2);
		r.wide[corner * size_t(wide_cells + 1) + corner] = at(1, n);
		hills = std::move(r);
	}
	float high(vec p) const {
		return hills.at(p.x, p.y);
	}
	float steep(vec p) const { // metres up for each metre along
		float e = std::max(std::abs(p.x), std::abs(p.y)) < city_land::fine_half - 30.f ? 20.f : 110.f;
		return length({high(p + vec{e, 0.f}) - high(p - vec{e, 0.f}), high(p + vec{0.f, e}) - high(p - vec{0.f, e})}) / (2.f * e);
	}
	void level_ground(vec p, float flat) {
		pads.push_back({p, flat, to_water(p) < 120.f + flat ? 0.f : swell(p)});
	}
	void grade_rails() { // never steeper than an engine can climb, and never above the land around it
		constexpr float climb = .025f * grade_step;
		for(auto const& r : kept.rails) {
			std::vector<float> g;
			float left = 0.f;
			for(size_t i = 1; i < r.size(); ++i) {
				vec a{r[i - 1].x, r[i - 1].y}, leg = vec{r[i].x, r[i].y} - a;
				float l = length(leg);
				for(; left < l; left += grade_step)
					g.push_back(swell(a + leg * (left / l)));
				left -= l;
			}
			g.push_back(g.back());
			auto ease = [&] {
				for(size_t i = 1; i < g.size(); ++i)
					g[i] = std::min(g[i], g[i - 1] + climb);
				for(size_t i = g.size() - 1; i > 0; --i)
					g[i - 1] = std::min(g[i - 1], g[i] + climb);
			};
			ease();
			size_t yard = std::min<size_t>(5, g.size()); // the station stands on level ground
			bool low = to_water({r[0].x, r[0].y}) < 190.f; // the banks are as low as the water
			std::fill_n(g.begin(), yard, low ? 0.f : *std::min_element(g.begin(), g.begin() + ptrdiff_t(yard)));
			ease();
			std::fill_n(g.begin(), yard, g[yard - 1]); // also where the line falls away from it
			grade.push_back(g);
		}
	}
	float glacis() const { // open ground kept in front of the wall
		return look.stone_walls ? 96.f : 122.f; // wide enough for outworks
	}
	bool under_wall(vec p, float room) const {
		float w = past_wall(p);
		return w > -18.f - room && w < glacis() + room;
	}

	void survey() {
		bool planned = look.grid;
		float a = s.coast ? s.sea : d.in(0.f, 2.f * pi);
		sea_dir = {std::sin(a), std::cos(a)};
		along = left_of(sea_dir);
		shore = kind == form::harbour ? d.in(190.f, 260.f) : kind == form::cape ? d.in(330.f, 430.f) : d.in(240.f, 420.f);
		river_half = s.wide_river ? d.in(38.f, 62.f) : d.in(9.f, 15.f);
		side_of_river = d.chance(.5f) ? 1.f : -1.f;
		river_at = side_of_river * (river_half + (kind == form::bridge ? d.in(115.f, 150.f) : kind == form::bend ? d.in(210.f, 270.f) : d.in(150.f, 260.f)));
		// the bed wanders, so move it until the market stays dry
		river_at -= (kind == form::bend ? 0.f : 260.f * noise(0.f, 17.f, seed)) + 60.f * noise(0.f, 19.f, seed);

		// the outline
		float turn = d.in(0.f, 2.f * pi), ratio = 1.f; // ratio of length to width
		axis = {std::cos(turn), std::sin(turn)};
		switch(kind) {
		case form::market: ratio = d.in(1.05f, 1.35f); break;
		case form::crossroads: pull = .5f; pull_width = 130.f; break;
		case form::fortress: pull = .12f; look.crooked = 0.f; break;
		case form::villages: pull = .3f; break;
		case form::harbour: axis = along; ratio = 1.35f; break;
		case form::waterfront: axis = along; ratio = d.in(1.7f, 2.f); break;
		case form::cape: axis = sea_dir; ratio = 1.3f; break;
		case form::bridge: axis = along; ratio = 1.2f; break;
		case form::bend: break;
		case form::riverside: axis = sea_dir; ratio = d.in(1.7f, 2.f); break;
		case form::castle: ratio = 1.15f; break;
		case form::valley: axis = s.river ? sea_dir : axis; ratio = 1.9f; break;
		}
		if(planned) { // the streets are laid out along the town
			squarish = true;
			ratio = std::min(ratio, 1.5f);
			if(s.houses == style::east_asian) { // and by the compass
				float quarter = std::round(std::atan2(axis.y, axis.x) / (pi * .5f)) * pi * .5f + d.in(-.06f, .06f);
				axis = {std::cos(quarter), std::sin(quarter)};
			}
		}
		longer = std::sqrt(ratio);
		if(kind == form::bridge)
			cores.push_back({along * (side_of_river * d.in(330.f, 400.f)), d.in(50.f, 110.f)});
		wall_radius = d.in(430.f, 540.f);
		wall_turn = d.in(0.f, 1.f);
		bastions = d.pick(4) + 10;
		if(kind == form::fortress) {
			wall_radius = 520.f;
			bastions = 8;
		} else if(squarish)
			bastions = 16;
	}

	void raise_castle() { // on the best spot near the market, before anything is built
		if(kind != form::castle)
			return;
		dice e(seed + 79);
		float best = -1e9f;
		for(int32_t i = 0; i < 60; ++i) {
			float a = e.in(0.f, 2.f * pi);
			vec p = vec{std::cos(a), std::sin(a)} * e.in(215.f, 300.f);
			float score = std::min(to_water(p), 300.f) + 1.5f * std::min(to_road(p), 90.f) + e.in(0.f, 30.f) - .2f * length(p);
			if(score > best) {
				best = score;
				knoll = p;
			}
		}
		knoll_high = e.in(34.f, 44.f);
	}

	// ----- streets -----

	void plan_rings() {
		static constexpr float radius[] = {48.f, 165.f, 330.f, 560.f, 880.f, 1300.f, 1820.f, 2450.f, town_radius};
		constexpr size_t rings = std::size(radius);
		bool wheel = kind == form::fortress;
		size_t rays = wheel ? 8 : kind == form::crossroads ? 10 : size_t(d.pick(3)) + 8;
		float turn = d.in(0.f, 2.f * pi);
		if(wheel)
			wall_turn = turn; // a bastion in front of every block, a gate on every other road
		std::vector<std::vector<vec>> node(rays, std::vector<vec>(rings));
		for(size_t i = 0; i < rays; ++i) {
			float bend = 0.f;
			for(size_t j = 0; j < rings; ++j) {
				bend += wheel ? 0.f : d.in(-.05f, .05f);
				float a = turn + (float(i) + bend) / float(rays) * 2.f * pi;
				node[i][j] = stretched(vec{std::cos(a), std::sin(a)} * ((wheel && j == 0 ? 78.f : radius[j]) * (wheel ? 1.f : d.in(.95f, 1.05f))));
			}
		}
		for(size_t i = 0; i < rays; ++i) {
			bool main = i % 2 == 0;
			float wide = main ? 8.f : 5.f;
			auto const &a = node[i], &b = node[(i + 1) % rays];
			bool next_main = (i + 1) % rays % 2 == 0;
			square.push_back({a[0], 0.f});
			for(size_t j = 1; j < rings; ++j) {
				cells.push_back({{a[j - 1], wide}, {a[j], j + 1 == rings ? 0.f : 5.5f}, {b[j], next_main ? 8.f : 5.f}, {b[j - 1], j == 1 ? 4.f : 5.5f}});
				if(!main)
					streets.push_back({a[j - 1], a[j], 4.5f});
				streets.push_back({a[j - 1], b[j - 1], 4.5f});
			}
			if(main) {
				auto road = a;
				if(kind == form::valley && std::abs(dot(unit(a.back()), axis)) < .6f)
					road.resize(5); // up the side of the valley and no further
				else
					road.push_back(a.back() * (4.8f * longer));
				roads.push_back(road);
			}
		}
		if(kind == form::villages)
			for(size_t i = 0; i < roads.size(); ++i) // one or two along every road
				for(size_t j = 3 + i % 2; j < 6; j += 2) {
					vec at = between(roads[i][j], roads[i][j + 1], d.in(0.f, .6f));
					if(length(at) < 1700.f)
						cores.push_back({at, length(at) * d.in(.45f, .7f)});
				}
	}

	void plan_grid() {
		float turn = std::atan2(axis.y, axis.x);
		float pace = d.in(300.f, 380.f);
		constexpr size_t mid = 10; // enough lines to reach the edge of the largest town
		std::vector<float> line;
		for(int32_t k = int32_t(mid); k >= 0; --k)
			line.push_back(-48.f - float(k) * pace);
		for(int32_t k = 0; k <= int32_t(mid); ++k)
			line.push_back(48.f + float(k) * pace);
		auto at = [&](size_t i, size_t j) { return turned({line[i], line[j]}, turn); };
		auto wide = [](size_t k) { return k == mid ? 8.f : 5.5f; }; // one line each way is the high street
		for(size_t i = 0; i + 1 < line.size(); ++i)
			for(size_t j = 0; j + 1 < line.size(); ++j) {
				shape c{{at(i, j), wide(j)}, {at(i + 1, j), wide(i + 1)}, {at(i + 1, j + 1), wide(j + 1)}, {at(i, j + 1), wide(i)}};
				if(spread(middle_of(c)) > town_radius)
					continue;
				if(i == mid && j == mid) {
					square = c;
					continue;
				}
				cells.push_back(c);
				for(size_t k = 0; k < 4; ++k)
					streets.push_back({c[k].p, c[(k + 1) % 4].p, 4.5f});
			}
		for(float sign : {-1.f, 1.f}) {
			roads.push_back({turned({sign * 48.f, -48.f}, turn), turned({sign * 11000.f, -48.f}, turn)});
			roads.push_back({turned({-48.f, sign * 48.f}, turn), turned({-48.f, sign * (kind == form::valley ? 800.f : 11000.f)}, turn)});
		}
		if(kind == form::villages)
			for(float x : {-1.f, 1.f})
				for(float y : {-1.f, 1.f})
					cores.push_back({turned(vec{x, y} * d.in(520.f, 1000.f), turn), d.in(400.f, 700.f)});
	}

	void divide(shape const& c, int32_t depth) {
		if(c.size() < 3)
			return;
		vec m = middle_of(c);
		float out = reach(m), area = area_of(c);
		float want = mix(mix(2900.f, 5600.f, ramp(200.f, 900.f, out)), 10500.f, ramp(900.f, 2000.f, out)) * (look.apart > .4f ? 1.25f : 1.f);
		if(area < want * d.in(1.1f, 1.7f) || depth > 12) {
			settle(c, m, out, area);
			return;
		}
		vec dir{1.f, 0.f};
		float longest = 0.f;
		for(size_t i = 0; i < c.size(); ++i) {
			vec e = c[(i + 1) % c.size()].p - c[i].p;
			if(length(e) > longest) {
				longest = length(e);
				dir = unit(e);
			}
		}
		float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
		vec ways[2] = {dir, left_of(dir)};
		for(auto const& p : c)
			for(int32_t k = 0; k < 2; ++k) {
				lo[k] = std::min(lo[k], dot(p.p, ways[k]));
				hi[k] = std::max(hi[k], dot(p.p, ways[k]));
			}
		int32_t k = hi[0] - lo[0] > hi[1] - lo[1] ? 0 : 1;
		vec n = turned(ways[k], d.in(-look.crooked, look.crooked));
		float stray = look.grid ? 0.f : .1f;
		vec through = m + ways[k] * ((hi[k] - lo[k]) * d.in(-stray, stray));
		float half = out < 260.f ? 2.8f : 4.2f, at = dot(through, n);
		shape one = clip(c, n, at, half), two = clip(c, n * -1.f, -at, half);
		if(one.size() < 3 || two.size() < 3) {
			settle(c, m, out, area);
			return;
		}
		for(size_t i = 0; i < one.size(); ++i) { // the cut is where the next corner lies on the line too
			vec a = one[i].p, b = one[(i + 1) % one.size()].p;
			if(std::abs(dot(a, n) - at) < .01f && std::abs(dot(b, n) - at) < .01f)
				streets.push_back({a, b, half * .85f});
		}
		divide(one, depth + 1);
		divide(two, depth + 1);
	}

	void settle(shape const& c, vec m, float out, float area) {
		if(to_water(m) < 6.f || out > city_size::widest || steep(m) > .32f) // the edge of a grown town is ragged
			return;
		if(std::any_of(c.begin(), c.end(), [](corner const& q) { return std::max(std::abs(q.p.x), std::abs(q.p.y)) > half_size - 20.f; }))
			return; // off the detailed ground
		use as = use::houses;
		float roll = d.unit();
		if(out > 230.f && roll < .035f)
			as = use::park;
		else if(out > 330.f && roll < .052f && area > 2500.f)
			as = use::holy;
		blocks.push_back({c, year_at(out), as});
	}

	// ----- room for what the game builds -----

	vec shore_at(float v) const {
		return along * v + sea_dir * coastline(v);
	}
	vec off_shore(float v) const { // straight out to sea
		vec t = unit(shore_at(v + 12.f) - shore_at(v - 12.f));
		return left_of(t) * -1.f;
	}
	static place facing(vec p, vec dir) {
		return {p.x, p.y, std::atan2(dir.y, dir.x)};
	}
	void keep_clear(vec p, float room) {
		blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [&](block const& b) {
			if(length(middle_of(b.outline) - p) < room)
				return true;
			return std::any_of(b.outline.begin(), b.outline.end(), [&](corner const& c) { return length(c.p - p) < room; });
		}), blocks.end());
	}

	void set_aside() {
		dice e(seed + 77); // its own dice, so the streets stay what they were
		auto inside = [](vec p, float edge) { return std::abs(p.x) < half_size - edge && std::abs(p.y) < half_size - edge; };
		auto heading = [](float a) { return vec{std::cos(a), std::sin(a)}; };

		if(knoll_high > 0.f) {
			keep_clear(knoll, 78.f);
			kept.castle = {knoll.x, knoll.y, 0.f};
			pads.push_back({knoll, 62.f, swell(knoll)});
		}
		level_ground({}, 54.f); // the market
		{ // room for one large building and its square, should somebody need it
			float best = -1e9f;
			for(int32_t i = 0; i < 48; ++i) {
				vec out = heading(float(i) / 24.f * 2.f * pi), q = out * (i < 24 ? 145.f : 185.f);
				float score = std::min(to_water(q), 130.f) + .5f * std::min(to_road(q), 70.f) - 150.f * steep(q) - (i < 24 ? 0.f : 12.f);
				if(knoll_high > 0.f)
					score += std::min(length(q - knoll), 260.f);
				if(score > best) {
					best = score;
					kept.seat = facing(q, out);
				}
			}
			level_ground({kept.seat.x, kept.seat.y}, 72.f);
		}

		// railways: the two driest ways out, well apart
		std::vector<vec> line;
		float taken = -100.f;
		for(int32_t k = 0; k < 2; ++k) {
			float best = -1e9f, angle = 0.f;
			for(int32_t i = 0; i < 48; ++i) {
				float a = float(i) / 48.f * 2.f * pi, score = e.in(0.f, 3.f);
				if(taken > -50.f && std::cos(a - taken) > .35f)
					continue;
				for(float r = 560.f; r < 9000.f; r *= 1.12f) {
					vec q = heading(a) * r;
					score -= to_sea(q) < 90.f ? 30.f : to_river(q) < 20.f ? 2.f : 0.f;
					score -= r < 2200.f && to_road(q) < 45.f ? 1.5f : 0.f;
					score -= std::min(6.f, 22.f * std::max(0.f, steep(q) - .04f));
					score -= knoll_high > 0.f && length(q - knoll) < 260.f ? 9.f : 0.f;
				}
				if(score > best) {
					best = score;
					angle = a;
				}
			}
			if(best < -110.f) // nowhere to go by land
				break;
			taken = angle;
			vec out = heading(angle), side = left_of(out);
			float start = rim(angle) + glacis() + 95.f, bend = e.in(-.1f, .1f);
			std::vector<place> track;
			for(float r : {start, start + 160.f, start + 420.f, start + 900.f, 2400.f, 3600.f, 5600.f, 9000.f}) {
				vec q = out * r + side * (bend * std::max(0.f, r - start - 160.f) * (1.f - r / 12000.f));
				track.push_back({q.x, q.y, angle});
			}
			for(size_t i = 1; i < track.size(); ++i) {
				vec a{track[i - 1].x, track[i - 1].y}, b{track[i].x, track[i].y};
				for(float t = 0.f; t < length(b - a); t += 22.f) {
					vec q = between(a, b, t / length(b - a));
					if(spread(q) > town_radius * 1.2f)
						break;
					keep_clear(q, i == 1 ? 34.f : 15.f);
					line.push_back(q);
				}
			}
			kept.rails.push_back(track);
		}
		auto off_rails = [&](vec p, float room) { return std::all_of(line.begin(), line.end(), [&](vec q) { return length(p - q) > room; }); };

		// the harbour
		if(s.coast) {
			float from = s.river && std::abs(river_at) < 330.f ? river_half + 30.f : 0.f;
			for(int32_t i = 0; i < 18; ++i) {
				float v = (i % 2 ? -1.f : 1.f) * (from + 34.f + float(i / 2) * 62.f);
				vec q = shore_at(v), t = unit(shore_at(v + 12.f) - shore_at(v - 12.f));
				if(to_river(q) > 24.f)
					kept.quay.push_back(facing(q + off_shore(v) * 9.5f, t));
			}
			for(int32_t i = 0; i < 12; ++i)
				kept.navy.push_back(facing(shore_at(float(i % 6) * 92.f - 230.f) + sea_dir * (120.f + float(i / 6) * 75.f), along));
			for(int32_t i = 0; i < 28; ++i)
				kept.anchorage.push_back(facing(shore_at(float(i % 7) * 150.f - 450.f) + sea_dir * (520.f + float(i / 7) * 170.f), along));
			for(int32_t i = 0; i < 7; ++i)
				kept.blockade.push_back(facing(shore_at(float(i - 3) * 330.f) + sea_dir * 1900.f, along));
			struct turn_at {
				float v, out;
			};
			std::vector<turn_at> route{{520.f, 330.f}, {1900.f, 1000.f}, {4500.f, 2300.f}, {9000.f, 2900.f}};
			if(kind == form::harbour) // in between the heads and out again
				route = {{150.f, 380.f}, {330.f, 1080.f}, {1900.f, 1100.f}, {4500.f, 2300.f}, {9000.f, 2900.f}};
			for(size_t i = 0; i < route.size() * 2; ++i) {
				bool back = i < route.size();
				auto b = back ? route[route.size() - 1 - i] : route[i - route.size()];
				vec q = shore_at(back ? -b.v : b.v) + sea_dir * b.out;
				kept.lane.push_back({q.x, q.y, 0.f});
			}
			for(float v : {680.f, -680.f, 850.f, -850.f, 560.f, -560.f, 1000.f, -1000.f}) {
				vec out = off_shore(v), q = shore_at(v) - out * 43.f;
				if(kept.yards.size() < 2 && to_river(q) > 70.f && off_rails(q, 90.f) && to_road(q) > 40.f) {
					kept.yards.push_back(facing(q, out * -1.f));
					keep_clear(q, 62.f);
					pads.push_back({q, 70.f, 0.f});
				}
			}
		}

		// works: first just outside the wall, later ones further out
		for(int32_t i = 0; i < 10; ++i) {
			float r = glacis() + 150.f + float(i) * 125.f;
			for(int32_t n = 0; n < 90; ++n) {
				float a = e.in(0.f, 2.f * pi);
				vec q = heading(a) * (rim(a) + r + e.in(-50.f, 70.f));
				auto far_from = [&](std::vector<place> const& l, float room) { return std::all_of(l.begin(), l.end(), [&](place const& o) { return length(vec{o.x, o.y} - q) > room; }); };
				if(!inside(q, 120.f) || to_water(q) < 78.f || steep(q) > (n < 40 ? .07f : n < 65 ? .14f : .25f) || (knoll_high > 0.f && length(q - knoll) < 290.f) || to_road(q) < 62.f || !off_rails(q, n < 75 ? 180.f : 130.f) || !far_from(kept.works, n < 40 ? 330.f : 235.f) || !far_from(kept.yards, 170.f))
					continue;
				float turn = std::atan2(q.y, q.x) + pi * .5f;
				if(look.grid && !streets.empty())
					turn = std::atan2(streets[0].b.y - streets[0].a.y, streets[0].b.x - streets[0].a.x);
				kept.works.push_back({q.x, q.y, turn});
				level_ground(q, 108.f);
				keep_clear(q, 66.f);
				break;
			}
		}

		// the wall
		kept.ramparts = !look.stone_walls;
		kept.wall_top = look.stone_walls ? 13.f : 7.4f;
		for(int32_t i = 0; i < bastions; ++i) {
			float a = (float(i) + (look.stone_walls ? 0.f : .5f)) / float(bastions) * 2.f * pi;
			vec dir = rim_out(a + wall_turn), q = heading(a + wall_turn) * wall_line(a);
			if(to_water(q) < 24.f || to_road(q) < 20.f || steep(q) > .5f)
				continue;
			kept.bastions.push_back(facing(q, dir));
			vec w = q + dir * (look.stone_walls ? 56.f : 82.f);
			if(to_water(w) > 42.f && steep(w) < .25f && to_road(w) > 40.f && off_rails(w, 46.f))
				kept.outworks.push_back(facing(w, dir));
		}

		// fires and ruins: nearest first, so that a small town has them too
		std::vector<vec> burns;
		for(auto const& b : blocks) {
			vec m = middle_of(b.outline);
			if(b.as == use::houses && length(m) > 90.f && length(m) < wall_radius * .9f)
				burns.push_back(m);
		}
		std::stable_sort(burns.begin(), burns.end(), [](vec a, vec b) { return length(a) < length(b); });
		for(auto m : burns) {
			if(kept.fires.size() < 12 && std::all_of(kept.fires.begin(), kept.fires.end(), [&](place const& o) { return length(vec{o.x, o.y} - m) > 130.f; }))
				kept.fires.push_back({m.x, m.y, 0.f});
		}

		// guards: by turns at a corner of the market and beside a road where it passes the wall
		std::vector<place> corners, gates;
		for(size_t i = 0; i < square.size(); i += square.size() > 5 ? 2 : 1) {
			vec out = unit(square[i].p);
			corners.push_back(facing(out * 36.f, out));
		}
		for(auto const& r : roads)
			for(size_t i = 1; i < r.size(); ++i) {
				vec t = unit(r[i] - r[i - 1]), side = left_of(t);
				bool found = false;
				for(float at = 0.f; at < length(r[i] - r[i - 1]) && !found; at += 4.f) {
					vec q = r[i - 1] + t * at;
					if(length(q) > wall_radius * .6f && past_wall(q) > -12.f) {
						found = true;
						if(past_wall(q) < 30.f && to_water(q) > 14.f)
							gates.push_back(facing(q + side * 5.5f, t));
					}
				}
				if(found)
					break;
			}
		for(size_t i = 0; i < std::max(corners.size(), gates.size()); ++i)
			for(auto const* l : {&corners, &gates})
				if(i < l->size() && kept.posts.size() < 8)
					kept.posts.push_back((*l)[i]);

		// camps on two dry sides of the town, as far apart as can be
		float rough = s.land == lie::mountain ? .2f : .13f; // tents need gentle ground
		auto room_towards = [&](float a) {
			int32_t n = 0;
			for(float r = 950.f; r < 4600.f; r += 130.f)
				for(float w = -260.f; w <= 260.f; w += 130.f) {
					vec q = heading(a) * r + left_of(heading(a)) * w;
					n += inside(q, 90.f) && to_water(q) > 60.f && to_road(q) > 55.f && off_rails(q, 60.f) && steep(q) < rough ? 1 : 0;
				}
			return n;
		};
		float side[2] = {0.f, 0.f};
		int32_t best = -1;
		for(int32_t i = 0; i < 24; ++i)
			if(int32_t n = room_towards(float(i) / 24.f * 2.f * pi); n > best) {
				best = n;
				side[0] = float(i) / 24.f * 2.f * pi;
			}
		best = -1;
		for(int32_t i = 0; i < 24; ++i) {
			float a = float(i) / 24.f * 2.f * pi;
			if(std::cos(a - side[0]) > .2f)
				continue;
			if(int32_t n = room_towards(a); n > best) {
				best = n;
				side[1] = a;
			}
		}
		if(best < 6) // on a cape there may be only one dry side
			for(int32_t i = 0; i < 24; ++i) {
				float a = float(i) / 24.f * 2.f * pi;
				if(std::cos(a - side[0]) > .8f)
					continue;
				if(int32_t n = room_towards(a); n > best) {
					best = n;
					side[1] = a;
				}
			}
		for(int32_t k = 0; k < 2; ++k)
			for(float r = 950.f; r < 4600.f; r += 130.f)
				for(float w = -260.f; w <= 260.f; w += 130.f) {
					vec dir = heading(side[k]), q = dir * r + left_of(dir) * w;
					if(inside(q, 90.f) && to_water(q) > 60.f && to_road(q) > 55.f && off_rails(q, 60.f) && steep(q) < rough && std::all_of(kept.works.begin(), kept.works.end(), [&](place const& o) { return length(vec{o.x, o.y} - q) > 130.f; }))
					{
						auto camp = facing(q, left_of(dir));
						camp.distant = nearness(q);
						(k ? kept.foes : kept.friends).push_back(camp);
					}
				}
	}

	void light_streets() { // lamps in turn on either side, drawn from no dice so that the town stays what it was
		constexpr float apart = 20.f, cell = 14.f; // no two closer than this, which leaves room for one in a cell
		constexpr int32_t n = int32_t(2.f * half_size / cell) + 1;
		std::vector<vec> taken(size_t(n) * size_t(n), vec{1e6f, 1e6f});
		auto row = [&](vec a, vec b, float off) {
			float len = length(b - a);
			if(len < 20.f) // the streets at either end light it
				return;
			vec t = unit(b - a), side = left_of(t);
			auto count = int32_t((len - 16.f) / 32.f) + 1;
			for(int32_t i = 0; i < count; ++i) {
				vec p = a + t * (8.f + (len - 16.f) * (float(i) + .5f) / float(count)) + side * (i % 2 ? off : -off);
				if(std::abs(p.x) > half_size - 30.f || std::abs(p.y) > half_size - 30.f || to_water(p) < 3.f || (knoll_high > 0.f && length(p - knoll) < 80.f))
					continue;
				auto x = int32_t((p.x + half_size) / cell), y = int32_t((p.y + half_size) / cell);
				bool room = true; // streets between two blocks may be in the list twice
				for(int32_t j = std::max(0, y - 2); j <= std::min(n - 1, y + 2); ++j)
					for(int32_t k = std::max(0, x - 2); k <= std::min(n - 1, x + 2); ++k)
						room = room && length(taken[size_t(j) * size_t(n) + size_t(k)] - p) >= apart;
				if(!room)
					continue;
				taken[size_t(y) * size_t(n) + size_t(x)] = p;
				kept.lamps.push_back({p.x, p.y, 0.f});
			}
		};
		for(auto const& r : roads)
			for(size_t i = 1; i < r.size(); ++i)
				row(r[i - 1], r[i], 6.8f);
		for(auto const& k : streets)
			row(k.a, k.b, k.half + .3f);
	}

	// ----- buildings -----

	heap& heap_at(vec p) {
		auto k = [](float v) { return std::clamp(int32_t(std::floor((v + 3500.f) / 1000.f)), 0, 6); };
		return heaps[size_t(k(p.y) * 7 + k(p.x))];
	}
	bool dry(std::array<vec, 4> const& r, float room) const {
		return std::all_of(r.begin(), r.end(), [&](vec p) { return to_water(p) > room; });
	}
	int16_t wall_rule(vec p) const { // what stands where the wall runs has to wait until it is gone
		return under_wall(p, 12.f) ? int16_t(1) : int16_t(0);
	}

	std::pair<float, float> around(std::vector<vec> const& r) const { // lowest and highest ground below a building
		float low = 1e9f, top = -1e9f;
		for(size_t i = 0; i < r.size(); ++i)
			for(vec p : {r[i], between(r[i], r[(i + 1) % r.size()], .5f)}) {
				low = std::min(low, high(p));
				top = std::max(top, high(p));
			}
		return {low, top};
	}
	// Stands on a terrace of stone where the ground slopes
	void worship(heap& h, frame const& f, float size, rgb wall, rgb roof, uint32_t mark) {
		auto foot = ring(f.plot(-23.f * size, -16.f * size, 27.f * size, 16.f * size));
		auto [low, top] = around(foot);
		h.base = low;
		if(top - low > .3f) {
			rgb stone = blend(look.paving, hex(0x9a9080), .5f);
			h.box(foot, 0.f, top - low, stone, look.paving);
			h.lift = top - low;
		}
		holy_place(h, s.belief, f, size, wall, roof, mark);
		h.lift = 0.f;
	}

	void house(std::array<vec, 4> const& r, float deep_by, int32_t floors, float from, float to) {
		vec c = between(r[0], r[2], .5f);
		heap& h = heap_at(c);
		auto [low, top] = around(ring(r));
		if(top - low > 6.5f)
			return; // too steep for a house of this size
		h.base = low;
		h.life = {from <= float(always) ? always : as_year(from), to > float(last_year) ? never : as_year(to), wall_rule(c)};
		uint32_t mark = d.next();
		rgb wall = scaled(look.wall[size_t(d.pick(6))], d.in(.93f, 1.05f)), roof = scaled(look.roof[size_t(d.pick(4))], d.in(.92f, 1.06f));
		float storey = d.in(2.9f, 3.5f), eave = storey * float(floors) + .4f + top - low;
		windows w{storey, 1, mark, eave};
		if(look.flat || (floors > 3 && d.chance(.35f)))
			h.box(ring(r), 0.f, eave + .7f, wall, look.flat ? roof : hex(0x686560), w);
		else
			h.gable(r, eave, std::clamp(deep_by * look.pitch, 1.5f, 6.5f), wall, roof, w);
	}

	void terraces(shape const& plot, block const& b) {
		size_t n = plot.size();
		float room = 1e9f; // how far apart the closest pair of facing sides is
		for(size_t i = 0; i < n; ++i) {
			vec in = left_of(unit(plot[(i + 1) % n].p - plot[i].p));
			float far_side = 0.f;
			for(auto const& q : plot)
				far_side = std::max(far_side, dot(q.p - plot[i].p, in));
			room = std::min(room, far_side);
		}
		float out = reach(middle_of(plot));
		float deep_by = std::min(d.in(9.5f, 12.f), room * .48f);
		if(deep_by < 3.5f)
			return;
		for(size_t i = 0; i < n; ++i) {
			vec a = plot[i].p, e = plot[(i + 1) % n].p, t = unit(e - a), in = left_of(t);
			vec before = left_of(unit(a - plot[(i + n - 1) % n].p)), after = left_of(unit(plot[(i + 2) % n].p - e));
			float len = length(e - a);
			// the row starts behind the row of the side before and ends at the next street, front and back
			auto start = [&](float h) { float k = dot(t, before); return k > .25f ? (deep_by - h * dot(in, before)) / k : 0.f; };
			auto stop = [&](float h) { float k = dot(t, after); return k < -.25f ? len - h * dot(in, after) / k : len; };
			float f0 = std::max(0.f, start(0.f)), f1 = std::min(len, stop(0.f)), b0 = start(deep_by), b1 = stop(deep_by);
			if(f1 - f0 < 5.f || b1 - b0 < 4.f)
				continue;
			float pos = 0.f, span = f1 - f0;
			while(pos < span - 3.f) {
				float width = out < 320.f ? d.in(8.f, 13.f) : out < 900.f ? d.in(11.f, 18.f) : d.in(15.f, 25.f);
				if(span - pos - width < 7.f)
					width = span - pos;
				float k0 = pos / span, k1 = (pos + width) / span;
				pos += width;
				bool alone = d.chance(look.apart * (look.apart > .8f ? 1.f : ramp(60.f, 400.f, out)) + .25f * ramp(900.f, 2200.f, out));
				float born = b.year + d.in(0.f, 9.f), rebuilt = born + d.in(34.f, 93.f);
				bool again = d.chance(.55f) && rebuilt < float(last_year);
				std::array<vec, 4> r{a + t * mix(f0, f1, k0), a + t * mix(f0, f1, k1), a + t * mix(b0, b1, k1) + in * deep_by, a + t * mix(b0, b1, k0) + in * deep_by};
				if(!dry(r, 5.f) || (look.apart > .8f && d.chance(.3f)))
					continue;
				int32_t low = out < 250.f ? 2 + d.pick(2) : 1 + d.pick(2), high = 3 + d.pick(3);
				if(s.houses == style::african || s.houses == style::east_asian) {
					low = 1;
					high = 2 + d.pick(2);
				}
				if(alone) {
					std::array<vec, 4> y = r;
					vec c = between(r[0], r[2], .5f) + in * 1.5f;
					float hw = std::min(width * .5f - 1.2f, d.in(4.f, 6.5f)), hd = deep_by * d.in(.3f, .42f);
					if(hw < 2.f)
						continue;
					y = {c - t * hw - in * hd, c + t * hw - in * hd, c + t * hw + in * hd, c - t * hw + in * hd};
					house(y, hd * 2.f, low, born, again ? rebuilt : 9999.f);
				} else
					house(r, deep_by, low, born, again ? rebuilt : 9999.f);
				if(again)
					house(r, deep_by, high, rebuilt, 9999.f);
			}
		}
		// trees in the yards
		vec m = middle_of(plot);
		if(room > deep_by * 2.f + 9.f)
			for(int32_t i = d.pick(4) + 1; i > 0; --i)
				tree(m + vec{d.in(-1.f, 1.f), d.in(-1.f, 1.f)} * ((room * .5f - deep_by) * .7f), b.year + d.in(0.f, 20.f), 9999.f);
	}

	float turn_of(shape const& c) const {
		vec best;
		for(size_t i = 0; i < c.size(); ++i) {
			vec e = c[(i + 1) % c.size()].p - c[i].p;
			if(length(e) > length(best))
				best = e;
		}
		return std::atan2(best.y, best.x);
	}
	static float room_in(shape const& c, vec m) {
		float r = 1e9f;
		for(size_t i = 0; i < c.size(); ++i)
			r = std::min(r, dot(m - c[i].p, left_of(unit(c[(i + 1) % c.size()].p - c[i].p))));
		return r;
	}

	void build() {
		for(int32_t y = 0; y < 7; ++y)
			for(int32_t x = 0; x < 7; ++x) {
				heap h;
				h.middle = {float(x) * 1000.f - 3000.f, float(y) * 1000.f - 3000.f};
				heaps.push_back(h);
			}
		{ // the market, with whatever people gather around
			heap& h = heap_at({});
			h.life = {};
			worship(h, {{}, turn_of(square)}, 1.f, look.wall[3], look.roof[0], seed);
		}
		if(knoll_high > 0.f) {
			heap& h = heap_at(knoll);
			h.life = {};
			h.base = around(circle(knoll, 45.f, 24)).first;
			castle(h, s.houses, {knoll, seed % 628 * .01f}, look.wall[3], look.roof[0], seed);
		}
		for(auto& b : blocks) {
			shape plot = without_streets(b.outline);
			if(plot.size() < 3 || area_of(plot) < 90.f)
				continue;
			vec m = middle_of(plot);
			float room = room_in(plot, m);
			if(b.as != use::houses && (room < 24.f || to_water(m) < room * 1.5f || steep(m) > .12f))
				b.as = use::houses;
			heap& h = heap_at(m);
			h.life = {as_year(b.year + 4.f), never, wall_rule(m)};
			if(b.as == use::houses)
				terraces(plot, b);
			else if(b.as == use::holy) {
				worship(h, {m, turn_of(plot)}, std::min(.95f, room / 27.f), look.wall[size_t(d.pick(6))], look.roof[size_t(d.pick(4))], d.next());
				for(auto p : circle(m, room * .9f, 12))
					tree(p, b.year + 4.f, 9999.f);
			} else
				for(int32_t i = int32_t(area_of(plot) / 190.f); i > 0; --i) {
					vec p = m + vec{d.in(-1.f, 1.f), d.in(-1.f, 1.f)} * (room * 1.3f);
					if(room_in(plot, p) > 3.f)
						tree(p, b.year + d.in(0.f, 12.f), 9999.f);
				}
		}
		for(int32_t i = 0; i < 230; ++i) { // farms, gone once the town gets there
			frame f{turned({d.in(330.f, 3250.f), 0.f}, d.in(0.f, 2.f * pi)), d.in(0.f, pi)};
			if(std::abs(f.at.x) > 3300.f || std::abs(f.at.y) > 3300.f || to_water(f.at) < 45.f || to_road(f.at) < 30.f || under_wall(f.at, 30.f) || steep(f.at) > .2f || reserved(f.at) || reserved(f(0.f, 20.f)))
				continue;
			float gone = overgrown_at(reach(f.at)) - 3.f;
			if(gone < 1755.f || d.chance(1.f - std::max(.25f, soil.tilled)))
				continue;
			house(f.plot(-9.f, -3.5f, 9.f, 3.5f), 7.f, 1, float(always), gone);
			house(f.plot(-9.f, 9.f, 3.f, 16.f), 7.f, 1, float(always), gone);
			for(int32_t k = 0; k < 4; ++k)
				tree(f(d.in(-16.f, 16.f), d.in(18.f, 24.f)), float(always), gone);
		}
	}

	void clear_posts() { // a house may have been squeezed in right beside a gate
		std::erase_if(kept.posts, [&](place const& g) {
			return std::any_of(heaps.begin(), heaps.end(), [&](heap const& h) {
				return std::any_of(h.v.begin(), h.v.end(), [&](vertex const& q) { return length(h.middle + vec{float(q.at[0]) * .05f, float(q.at[2]) * -.05f} - vec{g.x, g.y}) < 1.5f; });
			});
		});
	}

	// ----- trees and walls -----

	bool reserved(vec p) const {
		if(knoll_high > 0.f && length(p - knoll) < 46.f)
			return true;
		for(auto const& w : kept.works)
			if(std::abs(w.x - p.x) < 62.f && std::abs(w.y - p.y) < 62.f)
				return true;
		for(auto const& r : kept.rails)
			for(size_t i = 1; i < r.size(); ++i)
				if(to_segment(p, {r[i - 1].x, r[i - 1].y}, {r[i].x, r[i].y}) < 11.f)
					return true;
		return false;
	}

	void tree(vec p, float from, float to) {
		if(to_water(p) < 4.f || std::abs(p.x) > half_size || std::abs(p.y) > half_size || reserved(p))
			return;
		float h = d.in(6.f, 13.f) * (s.soil == ground::arctic || s.soil == ground::dry || s.soil == ground::desert ? .7f : 1.f);
		int16_t t[7] = {int16_t(p.x * 8.f), int16_t(p.y * 8.f), int16_t(h * 10.f), int16_t(h * d.in(2.8f, 4.2f)), int16_t(from), int16_t(to), under_wall(p, 2.f) ? int16_t(1) : int16_t(0)};
		trees.insert(trees.end(), std::begin(t), std::end(t));
	}

	bool is_wild(vec p) const { // the same answer for the picture and for the trees
		return steep(p) > .24f || noise(p.x / 540.f, p.y / 540.f, seed + 31) * .5f + noise(p.x / 170.f, p.y / 170.f, seed + 32) * .18f + .5f > soil.tilled;
	}

	void plant() {
		for(int32_t i = 0; i < 19000; ++i) {
			vec p{d.in(-half_size, half_size), d.in(-half_size, half_size)};
			bool wild = is_wild(p);
			if(!d.chance(wild ? soil.trees * (1.f - ramp(.42f, .6f, steep(p))) : soil.trees * .06f) || to_road(p) < 13.f)
				continue;
			float gone = overgrown_at(reach(p)) - 2.f;
			if(gone > 1750.f)
				tree(p, float(always), gone);
		}
		if(s.soil != ground::desert)
			for(auto const& r : roads) // an avenue on the way out
				for(size_t k = 1; k < r.size(); ++k) {
					vec t = unit(r[k] - r[k - 1]), side = left_of(t);
					for(float at = 0.f; at < std::min(length(r[k] - r[k - 1]), 4500.f); at += 19.f)
						for(float w : {-10.5f, 10.5f}) {
							vec p = r[k - 1] + t * at + side * w;
							if(past_wall(p) > 130.f && length(p) < 3300.f)
								tree(p, float(always), overgrown_at(reach(p)));
						}
				}
	}

	void fortify() {
		int32_t per = 12, n = bastions * per;
		auto spot = [&](int32_t i, float out) {
			float a = float(i) / float(n) * 2.f * pi;
			return turned({wall_line(a), 0.f}, a + wall_turn) + rim_out(a + wall_turn) * out;
		};
		auto stands = [&](int32_t i) {
			vec a = spot(i, 0.f), b = spot(i + 1, 0.f);
			return to_water(a) > 14.f && to_water(b) > 14.f && std::min(to_road(a), to_road(b)) > 11.f && steep(a) < .5f;
		};
		if(look.stone_walls) {
			rgb stone = blend(look.wall[0], hex(0xa89a82), .6f);
			for(int32_t i = 0; i < n; ++i) {
				if(!stands(i % n))
					continue;
				vec c = spot(i, 0.f);
				heap& h = heap_at(c);
				h.life = {always, never, 2};
				h.drape = &hills;
				h.box({spot(i, -2.5f), spot(i, 2.5f), spot(i + 1, 2.5f), spot(i + 1, -2.5f)}, 0.f, 9.f, stone, scaled(stone, .9f));
				if(i % (per / 2) == 0)
					h.box(circle(c, 6.f, 8), 0.f, 13.f, scaled(stone, .96f), scaled(stone, .85f));
				h.drape = nullptr;
			}
			return;
		}
		static constexpr float across[] = {-15.f, -6.f, 4.f, 11.f}, height[] = {0.f, 7.f, 7.6f, 0.f};
		for(int32_t i = 0; i < n; ++i) {
			if(!stands(i))
				continue;
			auto base = uint32_t(earth.size() / 3);
			for(int32_t e = 0; e < 2; ++e)
				for(size_t k = 0; k < 4; ++k) {
					vec p = spot(i + e, across[k]);
					earth.push_back(int16_t(p.x * 8.f));
					earth.push_back(int16_t(p.y * 8.f));
					earth.push_back(int16_t(height[k] * 100.f));
				}
			for(uint32_t k = 0; k < 3; ++k)
				for(uint32_t q : {k, k + 1, k + 5, k, k + 5, k + 4})
					earth_ix.push_back(base + q);
			for(uint32_t e : {0u, 4u})
				if(!stands(e == 0u ? (i + n - 1) % n : (i + 1) % n)) // close the open end at a gate
					for(uint32_t q : {0u, 1u, 2u, 0u, 2u, 3u})
						earth_ix.push_back(base + e + q);
		}
	}

	// ----- pictures -----

	rgb water(vec p) const {
		float w = -to_water(p);
		return blend(shallow, deep, std::clamp(w / 160.f, 0.f, 1.f));
	}

	rgb country(vec p, bool fine) const {
		float w = to_water(p);
		if(w < 0.f)
			return water(p);
		rgb c;
		if(is_wild(p))
			c = blend(soil.wild_low, soil.wild_high, .5f + .5f * (.6f * noise(p.x / 90.f, p.y / 90.f, seed + 41) + .4f * noise(p.x / 23.f, p.y / 23.f, seed + 42)));
		else {
			constexpr float acre = 190.f;
			float bx = p.x / acre, by = p.y / acre, near1 = 1e9f, near2 = 1e9f;
			int32_t ix = int32_t(std::floor(bx)), iy = int32_t(std::floor(by));
			uint32_t mark = 0;
			for(int32_t y = iy - 1; y <= iy + 1; ++y)
				for(int32_t x = ix - 1; x <= ix + 1; ++x) {
					vec q{float(x) + .15f + .7f * cell_value(x, y, seed + 51), float(y) + .15f + .7f * cell_value(x, y, seed + 52)};
					float l = length(q - vec{bx, by});
					if(l < near1) {
						near2 = near1;
						near1 = l;
						mark = scramble(uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ seed);
					} else
						near2 = std::min(near2, l);
				}
			c = soil.field[mark % 5];
			if(fine) {
				float a = float(mark >> 8 & 255) / 255.f * pi, band = (p.x * std::cos(a) + p.y * std::sin(a)) / 21.f;
				if(mark >> 16 & 1)
					c = blend(c, soil.field[(mark >> 4) % 5], .55f * ramp(-.15f, .15f, std::sin(band * 2.f)));
				c = blend(c, scaled(soil.wild_low, .8f), .6f * (1.f - ramp(.012f, .045f, near2 - near1))); // hedges
			}
		}
		if(s.land >= lie::hilly) { // bare rock where it is steep, snow on the peaks
			float up = high(p);
			c = blend(c, blend(hex(0x8b8475), hex(0xa79d8a), .5f + .5f * noise(p.x / 60.f, p.y / 60.f, seed + 43)), ramp(.36f, .58f, steep(p)) * .85f);
			c = blend(c, blend(soil.wild_high, hex(0x99937f), .6f), ramp(190.f, 330.f, up) * .7f);
			if(s.soil != ground::desert && s.soil != ground::jungle)
				c = blend(c, hex(0xe9edf0), ramp(390.f, 470.f, up + 60.f * noise(p.x / 240.f, p.y / 240.f, seed + 44)));
		}
		if(w < 11.f)
			c = blend(hex(0xcdbb8b), c, w / 11.f * .6f);
		return c;
	}

	void paint(town& t) {
		{
			canvas land(t.land, 2048, half_size);
			land.all([&](int32_t x, int32_t y, vec p) { land.set(x, y, country(p, true)); });
			auto on_land = [&](vec p) { return to_sea(p) > 1.f; }; // a river gets a bridge, the sea doesn't
			for(auto const& r : roads)
				for(size_t i = 1; i < r.size(); ++i)
					land.stroke(r[i - 1], r[i], 4.5f, blend(look.street, soil.wild_high, .15f), on_land);
		}
		{
			canvas built(t.built, 2048, half_size);
			built.all([&](int32_t x, int32_t y, vec p) {
				built.set(x, y, to_water(p) < 0.f ? water(p) : scaled(look.paving, 1.f + .05f * noise(p.x / 31.f, p.y / 31.f, seed + 61)));
			});
			rgb grass = blend(soil.wild_low, soil.wild_high, .55f);
			for(auto const& b : blocks)
				built.fill(without_streets(b.outline), [&](int32_t x, int32_t y, vec p) {
					if(to_water(p) < 1.f)
						return;
					if(b.as == use::park)
						built.set(x, y, grass);
					else if(b.as == use::houses && look.apart > .4f)
						built.set(x, y, blend(look.paving, grass, .6f));
				});
			auto dry_land = [&](vec p) { return to_water(p) > 2.f; };
			for(auto const& k : streets)
				built.stroke(k.a, k.b, k.half, look.street, dry_land);
			for(auto const& r : roads)
				for(size_t i = 1; i < r.size(); ++i)
					built.stroke(r[i - 1], r[i], 6.5f, scaled(look.street, .96f), [&](vec p) { return to_sea(p) > 1.f; });
		}
		{ // red: the year the town gets here, green: kept clear for the wall, blue: moat
			canvas mask(t.mask, 1024, half_size);
			mask.all([&](int32_t x, int32_t y, vec p) {
				float w = past_wall(p);
				bool clear = w > -18.f && w < glacis() && to_water(p) > 0.f && to_road(p) > 9.f;
				bool moat = clear && !look.stone_walls && w > 16.f && w < 42.f;
				mask.set(x, y, {255, uint8_t(clear ? 255 : 0), uint8_t(moat ? 255 : 0)});
			});
			auto reached = [&](shape const& c, float year) {
				auto v = uint8_t(std::clamp(year - 1740.f, 0.f, 245.f));
				mask.fill(c, [&](int32_t x, int32_t y, vec p) {
					if(to_water(p) > -4.f)
						mask.at(x, y)[0] = v;
				});
			};
			for(auto const& b : blocks)
				reached(b.outline, b.year);
			reached(square, 1740.f);
		}
		{
			canvas wide(t.far_land, 1024, far_half);
			wide.all([&](int32_t x, int32_t y, vec p) { wide.set(x, y, country(p, false)); });
		}
	}

	// ----- putting it together -----

	template<typename T>
	static void append(std::vector<char>& out, T const* data, size_t n) {
		if(n == 0)
			return;
		size_t at = out.size();
		out.resize(at + n * sizeof(T));
		std::memcpy(out.data() + at, data, n * sizeof(T));
	}

	void write(std::vector<char>& out) const {
		struct part {
			float x, z;
			uint32_t first, count, base;
		};
		std::vector<part> parts;
		uint32_t corners = 0, indices = 0;
		for(auto const& h : heaps)
			if(!h.ix.empty()) {
				parts.push_back({h.middle.x, -h.middle.y, indices, uint32_t(h.ix.size()), corners});
				corners += uint32_t(h.v.size());
				indices += uint32_t(h.ix.size());
			}
		uint32_t const head[3] = {1, uint32_t(parts.size()), 7};
		uint32_t const size[7] = {corners * uint32_t(sizeof(vertex)), indices * 4, uint32_t(trees.size() * 2), uint32_t(earth.size() * 2), uint32_t(earth_ix.size() * 4), 0, 0};
		size_t total = 16 + parts.size() * sizeof(part) + sizeof(size);
		for(auto v : size)
			total += v;
		out.reserve(total);
		append(out, "CITY", 4);
		append(out, head, 3);
		append(out, parts.data(), parts.size());
		append(out, size, 7);
		for(auto const& h : heaps)
			append(out, h.v.data(), h.v.size());
		for(auto const& h : heaps)
			append(out, h.ix.data(), h.ix.size());
		append(out, trees.data(), trees.size());
		append(out, earth.data(), earth.size());
		append(out, earth_ix.data(), earth_ix.size());
	}
};

} // namespace

float year_of(float people) {
	float k = std::log(std::clamp(people, city_size::smallest, city_size::largest) / city_size::smallest) / std::log(city_size::largest / city_size::smallest);
	return 1745.f + k * (float(last_year) - 1745.f);
}

float reach_of(float people) {
	return city_size::outskirts(people);
}

form form_of(site const& s) {
	float r = dice(s.seed ^ 0x2c1b3c6du).unit();
	bool european = s.houses == style::northern || s.houses == style::southern, hilly = s.land >= lie::hilly;
	struct odds {
		form f;
		float share;
	};
	auto pick = [r](std::initializer_list<odds> l) {
		float all = 0.f, sum = 0.f;
		for(auto const& o : l)
			all += o.share;
		for(auto const& o : l)
			if((sum += o.share) >= r * all && o.share > 0.f)
				return o.f;
		return form::market;
	};
	if(s.coast)
		return pick({{form::cape, s.cape ? 5.f : 0.f}, {form::harbour, 4.f}, {form::waterfront, hilly ? 1.f : 3.f}, {form::castle, hilly ? 2.5f : 0.f}, {form::bridge, s.river ? 2.f : 0.f}});
	if(s.land == lie::mountain)
		return pick({{form::valley, 3.f}, {form::castle, 2.f}});
	if(s.river)
		return pick({{form::bridge, 3.f}, {form::bend, 3.f}, {form::riverside, 3.f}, {form::castle, hilly ? 5.f : 0.f}});
	if(hilly)
		return pick({{form::castle, 5.f}, {form::market, 1.5f}, {form::crossroads, 1.5f}, {form::villages, 1.f}});
	return pick({{form::market, 3.f}, {form::crossroads, 3.f}, {form::fortress, european ? 2.5f : 0.f}, {form::villages, s.houses == style::african ? 9.f : european ? 1.f : 3.f}});
}

town make(site const& s) {
	builder b(s);
	b.survey(); // where water, roads and castle are decides where the hills can be, and the hills where people build
	if(b.look.grid)
		b.plan_grid();
	else
		b.plan_rings();
	b.raise_castle();
	b.lay_ground();
	for(auto const& c : b.cells)
		b.divide(c, 0);
	b.set_aside();
	b.grade_rails();
	b.lay_ground();
	b.light_streets();
	b.build();
	b.clear_posts();
	b.plant();
	b.fortify();
	town t;
	b.paint(t);
	b.write(t.file);
	t.places = b.kept;
	t.shape = b.kind;
	t.hills = b.hills;
	return t;
}

} // namespace city_gen
