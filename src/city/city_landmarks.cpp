#include "city_landmarks.hpp"
#include <algorithm>
#include <cmath>

namespace city_view {

namespace {

using city_flavour::landmark;

constexpr float pi = 3.14159265f;
constexpr uint32_t brick = 0x9a4b38, slate = 0x4a4f57, copper = 0x6fa58c, tar = 0x4a3626, shingle = 0x3b332c, red = 0x8f3b2b, white = 0xe8e2d2, ochre = 0xd3a446, log_wood = 0x7a5b3c, plank = 0xa98a5c, stone = 0x8f897d, bark = 0x7b6248, dark = 0x2c2a29, turf = 0x6f7b45, dirt = 0x9a8b72;

glm::u8vec4 panes(float storey, float height, int32_t seed = 1, int32_t kind = 1) {
	return glm::u8vec4(uint8_t(storey * 10.f), uint8_t(kind), uint8_t(seed * 37 % 251), uint8_t(std::min(255.f, height * 2.f)));
}
ring box(float x0, float y0, float x1, float y1) {
	return ring{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}
ring round(float x, float y, float r, int32_t n, float turn = 0.f) {
	ring q;
	for(int32_t i = 0; i < n; ++i)
		q.emplace_back(x + std::cos(turn + float(i) / float(n) * 2.f * pi) * r, y + std::sin(turn + float(i) / float(n) * 2.f * pi) * r);
	return q;
}
void pad(pile& p, ring const& r) {
	p.block(r, 0.f, .12f, dirt, dirt);
}
void spire(pile& p, float x0, float y0, float x1, float y1, float z0, float z1, uint32_t colour) {
	p.loft(box(x0, y0, x1, y1), z0, round((x0 + x1) * .5f, (y0 + y1) * .5f, .08f, 4, -pi * .75f), z1, colour);
}
// A house that may stand on top of something. The ridge runs east if "east" is set, otherwise north.
void house(pile& p, float x0, float y0, float x1, float y1, float z0, float eave, float rise, uint32_t wall, uint32_t roof, bool east, glm::u8vec4 info = glm::u8vec4(0), float over = .5f) {
	auto r = east ? box(x0, y0, x1, y1) : ring{{x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}}; // the first edge runs along the ridge
	p.walls(r, z0, eave, wall, info);
	glm::vec3 a((r[1] + r[2]) * .5f, eave + rise), b((r[3] + r[0]) * .5f, eave + rise);
	p.quad({r[1], eave}, {r[2], eave}, a, a, wall);
	p.quad({r[3], eave}, {r[0], eave}, b, b, wall);
	auto t = glm::normalize(r[1] - r[0]) * over, n = glm::normalize(r[2] - r[1]) * over;
	float half = glm::distance(r[1], r[2]) * .5f, low = eave - rise / half * over;
	a += glm::vec3(t, 0.f);
	b -= glm::vec3(t, 0.f);
	p.quad({r[0] - t - n, low}, {r[1] + t - n, low}, a, b, roof);
	p.quad({r[2] + t + n, low}, {r[3] - t + n, low}, b, a, roof);
}
void post(pile& p, float x, float y, float z0, float z1, float r = .2f, uint32_t colour = log_wood) {
	p.walls(round(x, y, r, 4, pi * .25f), z0, z1, colour);
}
void slab(pile& p, float x0, float y0, float x1, float y1, float z, uint32_t colour) { // a deck
	p.block(box(x0, y0, x1, y1), z - .25f, z, colour, colour);
}
void beam(pile& p, glm::vec3 a, glm::vec3 b, float wide, uint32_t colour) { // two crossed boards
	p.quad(a - glm::vec3(0.f, wide, 0.f), a + glm::vec3(0.f, wide, 0.f), b + glm::vec3(0.f, wide, 0.f), b - glm::vec3(0.f, wide, 0.f), colour);
	p.quad(a - glm::vec3(wide, 0.f, 0.f), a + glm::vec3(wide, 0.f, 0.f), b + glm::vec3(wide, 0.f, 0.f), b - glm::vec3(wide, 0.f, 0.f), colour);
}
void palisade(pile& p, ring const& r, float height) { // stakes with pointed tops
	for(size_t i = 0; i < r.size(); ++i) {
		auto a = r[i], b = r[(i + 1) % r.size()];
		auto n = std::max(1, int32_t(glm::distance(a, b) / 1.1f));
		for(int32_t k = 0; k < n; ++k) {
			auto c = glm::mix(a, b, float(k) / float(n)), d = glm::mix(a, b, float(k + 1) / float(n)), m = (c + d) * .5f;
			uint32_t colour = k % 3 ? log_wood : 0x6a4e34;
			p.quad({c, 0.f}, {d, 0.f}, {d, height}, {c, height}, colour);
			p.quad({c, height}, {d, height}, {m, height + .8f}, {m, height + .8f}, colour);
		}
	}
}
// Poles bent into an arch and covered with bark, the door to the east
void bark_hall(pile& p, float x0, float x1, float y, float half, float tall) {
	constexpr int32_t n = 8;
	float low = tall * .38f;
	auto at = [&](int32_t k) { // from south to north over the top
		float a = float(k) / float(n) * pi;
		return glm::vec2(y - std::cos(a) * half, low + (tall - low) * std::sin(a));
	};
	p.walls(box(x0, y - half, x1, y + half), 0.f, low, bark);
	for(int32_t k = 0; k < n; ++k) {
		auto a = at(k), b = at(k + 1);
		p.quad({x0, a.x, a.y}, {x1, a.x, a.y}, {x1, b.x, b.y}, {x0, b.x, b.y}, k % 2 ? 0x84694c : 0x735a42);
		p.quad({x1, y, low}, {x1, b.x, b.y}, {x1, a.x, a.y}, {x1, a.x, a.y}, bark);
		p.quad({x0, y, low}, {x0, a.x, a.y}, {x0, b.x, b.y}, {x0, b.x, b.y}, bark);
	}
	p.quad({x1 + .06f, y - 1.1f, 0.f}, {x1 + .06f, y + 1.1f, 0.f}, {x1 + .06f, y + 1.1f, 2.6f}, {x1 + .06f, y - 1.1f, 2.6f}, dark);
	for(float x = x0 + 4.f; x < x1 - 1.f; x += 5.f) // poles outside that hold the bark down
		for(float s : {-1.f, 1.f})
			p.quad({x - .12f, y + s * (half + .08f), 0.f}, {x + .12f, y + s * (half + .08f), 0.f}, {x + .12f, y + s * (half + .08f), low}, {x - .12f, y + s * (half + .08f), low}, plank);
}

void cathedral(pile& p) { // brick, with two slender spires at the front
	pad(p, box(-34.f, -19.f, 34.f, 19.f));
	house(p, -28.f, -6.5f, 22.f, 6.5f, 0.f, 17.f, 9.f, brick, copper, true, panes(8.f, 16.f, 3));
	for(float s : {-1.f, 1.f}) {
		float a = s * 6.5f, b = s * 11.5f;
		p.walls(box(-24.f, std::min(a, b), 20.f, std::max(a, b)), 0.f, 8.f, brick, panes(7.f, 7.5f, 5));
		if(s > 0.f)
			p.quad({20.f, b, 8.f}, {-24.f, b, 8.f}, {-24.f, a, 12.f}, {20.f, a, 12.f}, copper);
		else
			p.quad({-24.f, b, 8.f}, {20.f, b, 8.f}, {20.f, a, 12.f}, {-24.f, a, 12.f}, copper);
		for(float x = -20.f; x < 19.f; x += 7.6f) // buttresses
			p.block(box(x - .6f, std::min(b, b + s * 1.6f), x + .6f, std::max(b, b + s * 1.6f)), 0.f, 7.f, 0x8b4232, 0x8b4232);
		float t = s * 7.f;
		p.walls(box(20.f, t - 4.5f, 29.f, t + 4.5f), 0.f, 36.f, brick, panes(9.f, 35.f, 7));
		p.walls(box(19.7f, t - 4.8f, 29.3f, t + 4.8f), 18.f, 18.8f, white);
		p.walls(box(19.7f, t - 4.8f, 29.3f, t + 4.8f), 35.f, 36.f, white);
		spire(p, 19.7f, t - 4.8f, 29.3f, t + 4.8f, 36.f, 74.f, copper);
	}
	house(p, -12.f, -16.f, 0.f, 16.f, 0.f, 15.f, 8.f, brick, copper, false, panes(8.f, 14.f, 9));
	house(p, 20.f, -3.f, 28.f, 3.f, 0.f, 20.f, 5.f, brick, copper, true, panes(10.f, 19.f, 11));
	p.walls(round(-28.f, 0.f, 6.4f, 10), 0.f, 13.f, brick, panes(8.f, 12.f, 13));
	p.loft(round(-28.f, 0.f, 6.9f, 10), 13.f, round(-28.f, 0.f, .1f, 10), 20.f, copper);
	p.quad({29.1f, -1.8f, 0.f}, {29.1f, 1.8f, 0.f}, {29.1f, 1.8f, 5.f}, {29.1f, -1.8f, 5.f}, dark);
	p.walls(round(-6.f, 0.f, 1.3f, 6), 22.f, 27.f, copper);
	p.loft(round(-6.f, 0.f, 1.6f, 6), 27.f, round(-6.f, 0.f, .06f, 6), 37.f, copper);
}

void stave_church(pile& p) { // roof upon roof of tarred timber
	pad(p, box(-15.f, -11.f, 15.f, 11.f));
	p.walls(box(-9.f, -7.f, 9.f, 7.f), 0.f, 3.2f, tar);
	p.loft(box(-9.8f, -7.8f, 9.8f, 7.8f), 3.f, box(-6.f, -4.4f, 6.f, 4.4f), 6.2f, shingle);
	p.walls(box(-6.f, -4.4f, 6.f, 4.4f), 6.f, 9.2f, tar, panes(3.f, 9.f, 2));
	p.loft(box(-6.8f, -5.2f, 6.8f, 5.2f), 9.f, box(-4.6f, -3.f, 4.6f, 3.f), 11.2f, shingle);
	house(p, -4.6f, -3.f, 4.6f, 3.f, 11.f, 12.8f, 4.8f, tar, shingle, true, glm::u8vec4(0), .8f);
	p.walls(box(-1.3f, -1.3f, 1.3f, 1.3f), 16.f, 20.5f, tar);
	p.loft(box(-1.8f, -1.8f, 1.8f, 1.8f), 20.4f, box(-.9f, -.9f, .9f, .9f), 22.3f, shingle);
	spire(p, -1.f, -1.f, 1.f, 1.f, 22.3f, 29.f, shingle);
	for(float s : {-1.f, 1.f}) { // dragon heads at either end of the ridge
		float x = s * 5.4f;
		p.quad({x, -.14f, 17.2f}, {x + s * .9f, -.14f, 18.4f}, {x + s * 1.8f, -.14f, 20.f}, {x + s * .5f, -.14f, 18.6f}, tar);
		p.quad({x + s * 1.5f, -.14f, 19.2f}, {x + s * 2.7f, -.14f, 19.8f}, {x + s * 2.6f, -.14f, 20.3f}, {x + s * 1.6f, -.14f, 20.2f}, tar);
	}
	p.walls(round(-11.f, 0.f, 3.4f, 9), 0.f, 4.4f, tar);
	p.loft(round(-11.f, 0.f, 4.f, 9), 4.2f, round(-11.f, 0.f, .1f, 9), 9.5f, shingle);
	house(p, 9.f, -2.f, 12.f, 2.f, 0.f, 3.f, 2.6f, tar, shingle, true);
	p.quad({12.1f, -.9f, 0.f}, {12.1f, .9f, 0.f}, {12.1f, .9f, 2.4f}, {12.1f, -.9f, 2.4f}, dark);
	for(float x = -14.f; x <= 14.f; x += 2.f) // a low fence round the churchyard
		for(float s : {-1.f, 1.f})
			post(p, x, s * 10.5f, 0.f, 1.1f, .12f);
}

void citadel(pile& p) { // a star of stone and turf
	ring foot, top, inner;
	for(int32_t i = 0; i < 10; ++i) {
		float a = float(i) / 10.f * 2.f * pi, r = i % 2 ? 47.f : 71.f;
		glm::vec2 d(std::cos(a), std::sin(a));
		foot.push_back(d * r);
		top.push_back(d * (r - 3.f));
		inner.push_back(d * (r - 9.f));
	}
	p.loft(foot, 0.f, top, 6.2f, stone);
	p.loft(top, 6.2f, inner, 7.4f, turf);
	for(size_t i = 0; i < inner.size(); ++i) { // the yard, as a fan because a star has dents
		auto a = inner[i], b = inner[(i + 1) % inner.size()];
		p.quad({a, 7.4f}, {b, 7.4f}, {0.f, 0.f, 7.4f}, {0.f, 0.f, 7.4f}, 0xb3a68a);
		if(i % 2 == 0) { // guns on the points
			auto d = glm::normalize(a), s = glm::vec2(-d.y, d.x);
			for(float k : {-5.f, 0.f, 5.f}) {
				auto c = a - d * (k == 0.f ? 4.f : 10.f) + s * k;
				p.quad({c - s * .4f, 8.3f}, {c + s * .4f, 8.3f}, {c + s * .3f + d * 5.f, 8.6f}, {c - s * .3f + d * 5.f, 8.6f}, dark);
				p.block(round(c.x, c.y, 1.f, 6), 7.4f, 8.2f, log_wood, log_wood);
			}
		}
	}
	house(p, -26.f, -17.f, 14.f, -8.f, 7.4f, 14.5f, 4.5f, stone, slate, true, panes(3.4f, 14.f, 4));
	house(p, -26.f, 8.f, 14.f, 17.f, 7.4f, 14.5f, 4.5f, stone, slate, true, panes(3.4f, 14.f, 6));
	house(p, -30.f, -7.f, -22.f, 7.f, 7.4f, 12.f, 3.5f, white, slate, false, panes(3.2f, 11.5f, 8));
	p.walls(box(42.f, -3.5f, 49.f, 3.5f), 0.f, 11.f, stone); // the gate, with a clock over it
	p.walls(box(43.f, -2.5f, 48.f, 2.5f), 11.f, 17.f, white);
	p.walls(round(48.1f, 0.f, 1.4f, 8), 13.f, 15.8f, 0x37312b);
	p.loft(box(42.4f, -3.1f, 48.6f, 3.1f), 17.f, round(45.5f, 0.f, .1f, 4, -pi * .75f), 23.f, copper);
	p.quad({49.1f, -1.7f, 0.f}, {49.1f, 1.7f, 0.f}, {49.1f, 1.7f, 4.4f}, {49.1f, -1.7f, 4.4f}, dark);
}

void lighthouse(pile& p) {
	pad(p, round(0.f, 0.f, 14.f, 12));
	for(int32_t i = 0; i < 5; ++i) { // white with two red bands
		auto r = [](int32_t k) { return 4.2f - float(k) * .33f; };
		p.loft(round(4.f, 0.f, r(i), 12), float(i) * 5.2f, round(4.f, 0.f, r(i + 1), 12), float(i + 1) * 5.2f, i % 2 ? red : white);
	}
	p.block(round(4.f, 0.f, 3.6f, 12), 26.f, 26.6f, dark, 0x55504a);
	for(auto q : round(4.f, 0.f, 3.4f, 10))
		post(p, q.x, q.y, 26.6f, 27.8f, .07f, dark);
	p.walls(round(4.f, 0.f, 1.9f, 8), 26.6f, 30.f, 0xd9c98a, panes(3.4f, 127.f, 3));
	p.loft(round(4.f, 0.f, 2.3f, 8), 30.f, round(4.f, 0.f, .1f, 8), 32.8f, red);
	house(p, -11.f, -4.f, -3.5f, 5.f, 0.f, 3.4f, 3.f, red, slate, false, panes(3.2f, 3.4f, 5));
}

void fishing_huts(pile& p) { // red huts on posts over the water, and racks where the cod dries
	for(int32_t i = 0; i < 6; ++i) {
		float y = -27.f + float(i) * 10.6f, x = 24.f + float(i % 2) * 3.f;
		house(p, x, y - 3.2f, x + 11.f, y + 3.2f, 1.5f, 4.6f, 2.8f, i == 2 ? ochre : i == 4 ? white : red, i % 3 ? shingle : turf, true, panes(2.8f, 4.5f, i + 2));
		for(float dx : {.6f, 5.5f, 10.4f})
			for(float dy : {-2.8f, 2.8f})
				post(p, x + dx, y + dy, -1.5f, 1.5f);
		slab(p, x + 11.f, y - 2.4f, x + 16.f, y + 2.4f, 1.5f, plank);
		for(float dy : {-2.1f, 2.1f})
			post(p, x + 15.6f, y + dy, -1.5f, 2.5f);
	}
	slab(p, 20.f, -31.f, 24.f, 30.f, 1.5f, plank);
	for(float y = -30.f; y < 30.f; y += 6.f)
		post(p, 20.4f, y, -.5f, 1.5f);
	for(int32_t k = 0; k < 3; ++k) { // racks
		float x = -18.f + float(k) * 11.f;
		for(float y = -24.f; y <= 24.f; y += 6.f) {
			beam(p, {x - 2.6f, y, 0.f}, {x, y, 4.4f}, .12f, log_wood);
			beam(p, {x + 2.6f, y, 0.f}, {x, y, 4.4f}, .12f, log_wood);
		}
		for(float z : {2.2f, 3.3f, 4.3f}) {
			float off = (4.4f - z) * .59f;
			for(float s : {-1.f, 1.f})
				p.quad({x + s * off, -24.f, z}, {x + s * off, 24.f, z}, {x + s * off, 24.f, z - .75f}, {x + s * off, -24.f, z - .75f}, 0xcdbf9f);
		}
	}
}

void trading_post(pile& p) { // furs in, blankets and iron out
	pad(p, box(-27.f, -25.f, 27.f, 25.f));
	palisade(p, box(-26.f, -24.f, 26.f, 24.f), 3.6f);
	for(auto q : {glm::vec2(-25.f, -23.f), glm::vec2(25.f, 23.f)}) { // blockhouses at two corners
		p.walls(box(q.x - 3.f, q.y - 3.f, q.x + 3.f, q.y + 3.f), 0.f, 4.f, log_wood);
		p.walls(box(q.x - 4.f, q.y - 4.f, q.x + 4.f, q.y + 4.f), 4.f, 7.4f, 0x6a4e34);
		p.lid(ring{{q.x - 4.f, q.y - 4.f}, {q.x + 4.f, q.y - 4.f}, {q.x + 4.f, q.y + 4.f}, {q.x - 4.f, q.y + 4.f}}, 4.f, tar);
		p.loft(box(q.x - 4.6f, q.y - 4.6f, q.x + 4.6f, q.y + 4.6f), 7.3f, round(q.x, q.y, .1f, 4, -pi * .75f), 11.f, shingle);
	}
	for(float s : {-1.f, 1.f}) // the gate
		post(p, 26.f, s * 2.6f, 0.f, 6.2f, .4f);
	p.block(box(25.6f, -3.2f, 26.4f, 3.2f), 5.4f, 6.2f, log_wood, log_wood);
	p.quad({26.15f, -2.2f, 0.f}, {26.15f, 2.2f, 0.f}, {26.15f, 2.2f, 4.6f}, {26.15f, -2.2f, 4.6f}, dark);
	house(p, -18.f, -15.f, -9.f, 13.f, 0.f, 5.4f, 4.6f, white, shingle, false, panes(2.7f, 5.4f, 3)); // the factor's house
	house(p, -4.f, 10.f, 17.f, 18.f, 0.f, 3.8f, 3.6f, red, turf, true, panes(3.4f, 3.8f, 5)); // the store
	house(p, -4.f, -18.f, 15.f, -11.f, 0.f, 3.2f, 3.2f, log_wood, turf, true, panes(3.f, 3.2f, 7));
	for(int32_t i = 0; i < 5; ++i) { // pelts stretched on frames
		float y = -5.f + float(i) * 2.6f;
		p.quad({6.f, y, .5f}, {6.f, y + 1.8f, .5f}, {6.f, y + 1.8f, 2.6f}, {6.f, y, 2.6f}, i % 2 ? 0x5b4130 : 0x77583e);
	}
}

void longhouse(pile& p) { // the council's hall and two smaller ones around a fire
	pad(p, box(-25.f, -19.f, 25.f, 19.f));
	bark_hall(p, -23.f, 15.f, 0.f, 4.6f, 7.6f);
	bark_hall(p, -14.f, 8.f, 13.5f, 3.4f, 5.6f);
	bark_hall(p, -14.f, 8.f, -13.5f, 3.4f, 5.6f);
	p.block(round(20.f, 0.f, 1.5f, 8), 0.f, .5f, stone, dark);
	for(auto q : round(20.f, 0.f, 3.4f, 6))
		p.block(round(q.x, q.y, .5f, 5), 0.f, .5f, log_wood, plank);
}

void grain_elevator(pile& p) { // wagons unload on one side, lake ships load on the other
	pad(p, box(-26.f, -18.f, 24.f, 18.f));
	p.walls(box(-8.f, -12.f, 10.f, 12.f), 0.f, 25.f, 0x7c3a2c);
	for(float y = -8.f; y <= 8.f; y += 4.f) // boards that hold the bins together
		for(float x : {-8.1f, 10.1f})
			p.quad({x, y - .25f, 0.f}, {x, y + .25f, 0.f}, {x, y + .25f, 25.f}, {x, y - .25f, 25.f}, 0x6a3024);
	p.loft(box(-8.8f, -12.8f, 10.8f, 12.8f), 24.8f, box(-3.f, -10.f, 5.f, 10.f), 29.f, slate);
	house(p, -3.f, -10.f, 5.f, 10.f, 28.8f, 34.f, 4.f, 0x7c3a2c, slate, false, panes(3.5f, 68.f, 4));
	house(p, -18.f, -16.f, -8.f, 16.f, 0.f, 6.5f, 3.5f, log_wood, slate, false);
	p.walls(box(10.f, -3.f, 15.f, 3.f), 0.f, 21.f, 0x8a4535); // the leg that reaches out over the ships
	p.loft(box(9.6f, -3.4f, 15.4f, 3.4f), 21.f, box(9.6f, -.2f, 15.4f, .2f), 23.6f, slate);
	p.quad({15.f, -.8f, 17.f}, {15.f, .8f, 17.f}, {34.f, .8f, 7.f}, {34.f, -.8f, 7.f}, dark);
	p.quad({15.f, -.8f, 18.6f}, {15.f, .8f, 18.6f}, {34.f, .8f, 8.4f}, {34.f, -.8f, 8.4f}, 0x55504a);
	slab(p, 20.f, -20.f, 33.f, 20.f, 1.5f, plank);
	for(float y = -19.f; y < 20.f; y += 5.5f)
		for(float x : {26.f, 32.6f})
			post(p, x, y, -1.5f, 1.5f, .3f);
}

void mine(pile& p) { // the wheel over the shaft, the engine house and a heap of waste rock
	pad(p, box(-34.f, -22.f, 32.f, 22.f));
	for(float s : {-1.f, 1.f}) {
		beam(p, {8.f, s * 5.f, 0.f}, {2.f, s * 1.8f, 25.f}, .45f, tar);
		beam(p, {-4.f, s * 5.f, 0.f}, {0.f, s * 1.8f, 25.f}, .45f, tar);
		beam(p, {-17.f, s * 4.f, 2.f}, {-1.f, s * 1.8f, 23.f}, .4f, tar);
		for(float z : {7.f, 13.f, 19.f}) {
			float k = z / 25.f;
			beam(p, {8.f - 6.f * k, s * (5.f - 3.2f * k), z}, {-4.f + 4.f * k, s * (5.f - 3.2f * k), z}, .25f, log_wood);
		}
	}
	slab(p, -2.f, -2.6f, 4.f, 2.6f, 25.f, plank);
	for(int32_t i = 0; i < 12; ++i) { // the wheel
		float a = float(i) / 12.f * 2.f * pi, b = float(i + 1) / 12.f * 2.f * pi;
		auto at = [](float t, float r) { return glm::vec3(1.f + std::cos(t) * r, 0.f, 28.2f + std::sin(t) * r); };
		glm::vec3 side(0.f, .25f, 0.f);
		p.quad(at(a, 2.9f) - side, at(a, 2.9f) + side, at(b, 2.9f) + side, at(b, 2.9f) - side, dark);
		p.quad(at(a, 2.9f), at(b, 2.9f), at(b, 2.4f), at(a, 2.4f), dark);
		if(i % 3 == 0)
			beam(p, at(a, .1f), at(a, 2.6f), .1f, dark);
	}
	house(p, -32.f, -7.f, -16.f, 7.f, 0.f, 7.5f, 4.5f, brick, slate, true, panes(6.5f, 7.f, 3, 2));
	p.loft(round(-26.f, 12.f, 1.9f, 9), 0.f, round(-26.f, 12.f, 1.2f, 9), 27.f, brick);
	house(p, -4.f, -6.f, 9.f, 6.f, 0.f, 5.f, 3.f, red, shingle, true, panes(4.4f, 5.f, 5));
	p.loft(round(20.f, -8.f, 12.f, 11), 0.f, round(22.f, -8.f, 3.f, 11), 9.f, 0x6b655c);
	p.lid(round(22.f, -8.f, 3.f, 11), 9.f, 0x6b655c);
	house(p, 14.f, 9.f, 28.f, 15.f, 0.f, 3.2f, 2.8f, red, turf, true, panes(3.f, 3.2f, 7));
}

void longship_hall(pile& p) { // an old ship under a roof of its own, and a stone with runes
	pad(p, box(-21.f, -11.f, 21.f, 11.f));
	for(float x = -14.f; x <= 10.f; x += 4.8f)
		for(float s : {-1.f, 1.f})
			post(p, x, s * 6.6f, 0.f, 7.2f, .36f, tar);
	glm::vec3 a(-15.f, 0.f, 14.f), b(11.f, 0.f, 14.f);
	p.quad({-15.f, -8.f, 6.4f}, {11.f, -8.f, 6.4f}, b, a, shingle);
	p.quad({11.f, 8.f, 6.4f}, {-15.f, 8.f, 6.4f}, a, b, shingle);
	for(float x : {-15.f, 11.f}) // crossed boards at the ends, as on an old hall
		for(float s : {-1.f, 1.f})
			beam(p, {x, s * 8.f, 6.4f}, {x, -s * 1.8f, 16.2f}, .25f, tar);
	ring keel, rail;
	for(int32_t i = 0; i < 14; ++i) {
		float t = float(i) / 14.f * 2.f * pi, x = std::cos(t), y = std::sin(t);
		keel.emplace_back(-2.f + x * 8.5f, y * .5f);
		rail.emplace_back(-2.f + x * 11.5f, y * (2.6f - .6f * x * x));
	}
	p.loft(keel, .9f, rail, 3.1f, 0x5d4128);
	p.lid(rail, 2.7f, plank);
	for(int32_t i = 0; i < 7; ++i) // shields along the side
		for(float s : {-1.f, 1.f}) {
			float x = -9.f + float(i) * 2.3f;
			p.quad({x - .7f, s * 2.72f, 2.1f}, {x + .7f, s * 2.72f, 2.1f}, {x + .7f, s * 2.72f, 3.5f}, {x - .7f, s * 2.72f, 3.5f}, i % 3 == 0 ? red : i % 3 == 1 ? ochre : 0x37312b);
		}
	for(float s : {-1.f, 1.f}) { // stem and stern curl up
		beam(p, {-2.f + s * 11.f, 0.f, 2.6f}, {-2.f + s * 13.f, 0.f, 6.f}, .22f, 0x5d4128);
		beam(p, {-2.f + s * 13.f, 0.f, 6.f}, {-2.f + s * 12.2f, 0.f, 6.9f}, .25f, 0x5d4128);
	}
	p.loft(box(15.4f, -1.5f, 16.3f, 1.5f), 0.f, box(15.5f, -.8f, 16.1f, .7f), 4.6f, stone);
	p.quad({16.38f, -.8f, .8f}, {16.38f, .8f, .8f}, {16.24f, .5f, 3.9f}, {16.24f, -.5f, 3.9f}, red);
}

} // namespace

void raise_landmark(pile& p, landmark what) {
	switch(what) {
	case landmark::cathedral: cathedral(p); break;
	case landmark::stave_church: stave_church(p); break;
	case landmark::citadel: citadel(p); break;
	case landmark::lighthouse: lighthouse(p); break;
	case landmark::fishing_huts: fishing_huts(p); break;
	case landmark::trading_post: trading_post(p); break;
	case landmark::longhouse: longhouse(p); break;
	case landmark::grain_elevator: grain_elevator(p); break;
	case landmark::mine: mine(p); break;
	case landmark::longship_hall: longship_hall(p); break;
	}
}

std::vector<chimney_top> smoke_of(landmark what) {
	switch(what) {
	case landmark::longhouse: return {{20.f, 0.f, .6f, .2f, 0.f}, {-10.f, 0.f, 7.4f, .22f, 0.f}, {4.f, 0.f, 7.4f, .22f, 0.f}};
	case landmark::trading_post: return {{-13.f, 6.f, 9.5f, .25f, 0.f}};
	case landmark::mine: return {{-26.f, 12.f, 27.f, 1.3f, 1.f}};
	default: return {};
	}
}

} // namespace city_view
