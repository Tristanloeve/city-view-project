// Checks invented towns without starting the game, and can write one to disk to look at.
//   city_gen_test check <first seed> <how many>
//   city_gen_test write <folder> <seed> <style 0-6> <ground 0-6> <faith 0-4> <coast 0/1> <river 0-2> [sea in degrees] [land 0-3] [cape 0/1]
// Build: c++ -std=c++20 -O2 -I src/city tools/city_gen/city_gen_test.cpp src/city/city_gen.cpp
// The pictures are written as raw RGBA, first row north.
#include "city_gen.hpp"
#include "city_size.hpp"
#include <cmath>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <cmath>

using namespace city_gen;

namespace {

struct report {
	std::string wrong;
	size_t houses = 0; // corners of buildings
	size_t trees = 0;
	size_t standing_small = 0; // triangles standing with 2,000 and 150,000 townspeople
	size_t standing_big = 0;
};

// The same tests as renderer::load in city_gl.cpp, and then some that the graphics card can't report
char const* const form_names[] = {"market", "crossroads", "fortress", "villages", "harbour", "waterfront", "cape", "bridge", "bend", "riverside", "castle", "valley"};

// Water has to be level, and so has everything the game builds on
template<typename F>
void check_ground(town const& t, F&& fail) {
	auto const& p = t.places;
	auto high = [&](float x, float y) { return t.hills.at(x, y); };
	for(auto const* l : {&t.hills.fine, &t.hills.wide})
		for(float h : *l)
			if(!(h >= 0.f && h < 1500.f))
				fail("the ground is out of its mind");
	auto wet = [](picture const& i, float half, float x, float y) { // told by the colour, as the renderer does
		auto at = [&](float v) { return std::clamp(int32_t((v + half) / (2.f * half) * float(i.size)), 0, i.size - 1); };
		auto const* c = &i.rgba[(size_t(at(-y)) * size_t(i.size) + size_t(at(x))) * 4];
		return int(c[2]) - int(c[0]) > 30 && c[0] < 100;
	};
	for(float y = -3390.f; y < 3400.f; y += 23.f)
		for(float x = -3390.f; x < 3400.f; x += 23.f)
			if(wet(t.land, 3400.f, x, y) && high(x, y) > .05f)
				fail("water runs over a hill");
	for(float y = -9900.f; y < 9900.f; y += 90.f)
		for(float x = -9900.f; x < 9900.f; x += 90.f)
			if(std::max(std::abs(x), std::abs(y)) > 3450.f && wet(t.far_land, 10000.f, x, y) && high(x, y) > .5f)
				fail("water runs over a hill far out");
	for(float e = -3400.f; e < 3400.f; e += 17.f) // the two sheets have to meet
		for(float s : {-1.f, 1.f})
			if(std::abs(high(e, s * 3399.99f) - high(e, s * 3400.01f)) > .05f || std::abs(high(s * 3399.99f, e) - high(s * 3400.01f, e)) > .05f)
				fail("a gap between the near and the far ground");
	auto uneven = [&](place const& q, float u, float v) {
		float low = 1e9f, top = -1e9f;
		for(float a = -1.f; a < 1.1f; a += .25f)
			for(float b = -1.f; b < 1.1f; b += .25f) {
				float h = high(q.x + (a * u) * std::cos(q.turn) - b * v * std::sin(q.turn), q.y + (a * u) * std::sin(q.turn) + b * v * std::cos(q.turn));
				low = std::min(low, h);
				top = std::max(top, h);
			}
		return top - low;
	};
	for(auto const& q : p.works)
		if(uneven(q, 55.f, 40.f) > 1.f)
			fail("a factory stands on a slope");
	if(uneven(p.seat, 45.f, 45.f) > 1.5f)
		fail("the seat of government would stand on a slope");
	for(auto const& r : p.rails) {
		if(uneven(r[0], 30.f, 25.f) > 1.f)
			fail("a station stands on a slope");
		for(size_t i = 1; i < r.size(); ++i) {
			float dx = r[i].x - r[i - 1].x, dy = r[i].y - r[i - 1].y, l = std::sqrt(dx * dx + dy * dy);
			for(float k = 0.f; k + 30.f < l; k += 30.f) {
				float ax = r[i - 1].x + dx * k / l, ay = r[i - 1].y + dy * k / l, bx = ax + dx * 30.f / l, by = ay + dy * 30.f / l;
				if(std::max(std::abs(bx), std::abs(by)) < 3300.f && std::abs(high(ax, ay) - high(bx, by)) > 30.f * .06f)
					fail("a railway is too steep");
			}
		}
	}
	for(auto const* l : {&p.quay, &p.navy, &p.anchorage, &p.blockade, &p.lane})
		for(auto const& q : *l)
			if(std::max(std::abs(q.x), std::abs(q.y)) < 9900.f && !wet(std::max(std::abs(q.x), std::abs(q.y)) < 3390.f ? t.land : t.far_land, std::max(std::abs(q.x), std::abs(q.y)) < 3390.f ? 3400.f : 10000.f, q.x, q.y))
				fail("a ship lies on land");
	if(p.works.size() < 5)
		fail("no room for factories");
	if(p.friends.size() < 4 || p.foes.size() < 4)
		fail("no room for a camp");
}

report inspect(town const& t) {
	report r;
	auto const& f = t.file;
	auto fail = [&](char const* what) { if(r.wrong.empty()) r.wrong = what; };
	uint32_t head[3], len[7];
	if(f.size() < 16 || std::memcmp(f.data(), "CITY", 4) != 0) {
		fail("not a town file");
		return r;
	}
	std::memcpy(head, f.data() + 4, 12);
	if(head[0] != 1 || head[1] > 4096 || head[1] == 0 || head[2] != 7) {
		fail("bad header");
		return r;
	}
	struct part { float x, z; uint32_t first, count, base; };
	std::vector<part> parts(head[1]);
	size_t at = 16;
	std::memcpy(parts.data(), f.data() + at, parts.size() * sizeof(part));
	at += parts.size() * sizeof(part);
	std::memcpy(len, f.data() + at, 28);
	at += 28;
	size_t start[7];
	for(int i = 0; i < 7; ++i) {
		start[i] = at;
		at += len[i];
	}
	if(at != f.size()) {
		fail("lengths don't add up to the file");
		return r;
	}
	if(len[0] % 28 || len[1] % 12 || len[2] % 14 || len[3] % 6 || len[4] % 12)
		fail("a block has a broken element");
	size_t corners = len[0] / 28;
	r.houses = corners;
	r.trees = len[2] / 14;
	std::vector<int16_t> v(len[0] / 2);
	std::memcpy(v.data(), f.data() + start[0], len[0]);
	std::vector<uint32_t> ix(len[1] / 4), earth(len[4] / 4);
	std::memcpy(ix.data(), f.data() + start[1], len[1]);
	std::memcpy(earth.data(), f.data() + start[4], len[4]);
	float small = year_of(2000.f), big = year_of(150000.f);
	for(size_t p = 0; p < parts.size(); ++p) {
		size_t end = p + 1 < parts.size() ? parts[p + 1].base : corners;
		if(size_t(parts[p].first) + parts[p].count > ix.size()) {
			fail("a part reaches past the indices");
			return r;
		}
		for(uint32_t k = 0; k < parts[p].count; ++k) {
			size_t c = size_t(parts[p].base) + ix[parts[p].first + k];
			if(c >= end) {
				fail("an index points outside its part");
				return r;
			}
			int16_t const* q = &v[c * 14];
			if(std::abs(int(q[0])) >= 32760 || std::abs(int(q[2])) >= 32760)
				fail("a building sticks out of its square");
			float x = parts[p].x + float(q[0]) * .05f, y = -parts[p].z - float(q[2]) * .05f, foot = float(q[3]) * .05f;
			if(q[1] == 0 && foot > t.hills.at(x, y) + .3f)
				fail("a building floats above the ground");
			if(std::abs(parts[p].x + float(q[0]) * .05f) > 3400.f || std::abs(parts[p].z + float(q[2]) * .05f) > 3400.f)
				fail("a building stands off the ground");
			if(q[1] < 0)
				fail("a building goes underground");
			for(auto const& g : t.places.posts)
				if(std::hypot(parts[p].x + float(q[0]) * .05f - g.x, -parts[p].z - float(q[2]) * .05f - g.y) < 1.2f)
					fail("a house stands on a guard post");
			if(q[4] >= q[5])
				fail("a building is torn down before it is built");
			if(k % 3) { // no building is anywhere near this long
				int16_t const* o = &v[(size_t(parts[p].base) + ix[parts[p].first + k - 1]) * 14];
				if(std::hypot(float(q[0] - o[0]), float(q[2] - o[2])) > 120.f * 20.f)
					fail("a building is stretched out of shape");
			}
			if(k % 3 == 0) {
				r.standing_small += float(q[4]) <= small && float(q[5]) > small && q[6] != 2;
				r.standing_big += float(q[4]) <= big && float(q[5]) > big && q[6] != 2;
			}
		}
	}
	for(auto i : earth)
		if(i >= len[3] / 6)
			fail("an earthwork index is out of range");
	for(auto const* p : {&t.land, &t.built, &t.mask, &t.far_land})
		if(p->size <= 0 || p->rgba.size() != size_t(p->size) * size_t(p->size) * 4)
			fail("a picture has the wrong size");
	check_ground(t, fail);
	if(t.places.posts.size() < 3)
		fail("nowhere to put guards");
	if(t.places.fires.empty())
		fail("nowhere for a fire");
	return r;
}

// Square kilometres the town covers with this many people, from the picture the ground is drawn with
float covers(town const& t, float people) {
	size_t n = 0;
	float year = year_of(people), side = 6.8f / float(t.mask.size);
	for(size_t i = 0; i < t.mask.rgba.size(); i += 4)
		n += t.mask.rgba[i] < 250 && 1740.f + float(t.mask.rgba[i]) <= year;
	return float(n) * side * side;
}

// The size that is asked for and the size that comes out have to be each other's opposites
bool sizes_agree() {
	float last = 0.f;
	for(float people : {500.f, 5000.f, 60000.f, 99000.f, 101000.f, 250000.f, 1000000.f, 1900000.f}) {
		float r = city_size::reach_at(people);
		if(r <= last || std::abs(city_size::people_at(r) / people - 1.f) > .01f)
			return false;
		last = r;
	}
	return std::abs(city_size::reach_at(9e6f) - city_size::widest) < 1.f;
}

site any_site(uint32_t seed) {
	site s;
	s.seed = seed;
	s.houses = style(seed % 7);
	s.soil = ground(seed / 7 % 7);
	s.belief = faith(seed / 3 % 5);
	s.coast = seed % 2 == 0;
	s.sea = float(seed % 63) * .1f;
	s.river = seed % 3 != 0;
	s.wide_river = seed % 3 == 1;
	s.land = lie(seed / 5 % 4);
	s.cape = seed % 8 < 3;
	return s;
}

} // namespace

int main(int argc, char** argv) {
	if(argc >= 4 && std::strcmp(argv[1], "check") == 0) {
		auto first = uint32_t(std::atoi(argv[2])), n = uint32_t(std::atoi(argv[3]));
		size_t bad = 0, biggest = 0, fewest = size_t(-1);
		double slowest = 0., total = 0.;
		size_t shapes[forms] = {};
		static constexpr float sizes[] = {20000.f, 200000.f, 1000000.f, 2000000.f};
		double cover[4] = {0., 0., 0., 0.};
		size_t campless = 0;
		if(!sizes_agree()) {
			std::puts("city_size.hpp disagrees with itself");
			++bad;
		}
		for(uint32_t i = first; i < first + n; ++i) {
			auto a = std::chrono::steady_clock::now();
			town t = make(any_site(i));
			double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
			report r = inspect(t);
			++shapes[size_t(t.shape)];
			if(r.wrong.empty() && r.standing_small * 2 > r.standing_big)
				r.wrong = "the town hardly grows";
			if(r.wrong.empty() && r.standing_small < 200)
				r.wrong = "a small town is empty";
			float area[4];
			for(size_t k = 0; k < 4; ++k)
				cover[k] += area[k] = covers(t, sizes[k]);
			if(r.wrong.empty() && area[2] < area[1] * (t.shape == form::villages ? 1.25f : 1.4f))
				r.wrong = "a million people hardly take more room than 200,000";
			float out = reach_of(4000000.f) + 130.f; // room for a camp beside the largest town
			for(auto const* l : {&t.places.friends, &t.places.foes})
				campless += std::none_of(l->begin(), l->end(), [&](place const& p) { return std::hypot(p.x, p.y) > out; });
			if(r.wrong.empty() && i % 10 == 0) { // the same place must give the same town
				town u = make(any_site(i));
				if(u.file != t.file || u.land.rgba != t.land.rgba || u.built.rgba != t.built.rgba || u.mask.rgba != t.mask.rgba || u.far_land.rgba != t.far_land.rgba || u.hills.fine != t.hills.fine || u.hills.wide != t.hills.wide)
					r.wrong = "not the same town twice";
			}
			if(!r.wrong.empty()) {
				++bad;
				std::printf("seed %u, %s: %s (small %zu, big %zu)\n", i, form_names[size_t(t.shape)], r.wrong.c_str(), r.standing_small, r.standing_big);
			}
			slowest = std::max(slowest, ms);
			total += ms;
			biggest = std::max(biggest, t.file.size());
			fewest = std::min(fewest, r.standing_big);
		}
		std::printf("%u towns, %zu bad, average %.0f ms, slowest %.0f ms, biggest file %.1f MB, fewest triangles at 150,000 people %zu\n", n, bad, total / n, slowest, double(biggest) / 1e6, fewest);
		for(size_t k = 0; k < forms; ++k)
			std::printf("%s %zu%s", form_names[k], shapes[k], k + 1 < forms ? ", " : "\n");
		for(size_t k = 0; k < 4; ++k)
			std::printf("%.0f people: %.1f km2 on average\n", sizes[k], cover[k] / n);
		std::printf("camps without room beside the largest town: %zu of %u\n", campless, 2 * n);
		return bad ? 1 : 0;
	}
	if(argc >= 9 && std::strcmp(argv[1], "write") == 0) {
		auto arg = [&](int i) { return std::atoi(argv[i]); };
		site s;
		s.seed = uint32_t(arg(3));
		s.houses = style(arg(4));
		s.soil = ground(arg(5));
		s.belief = faith(arg(6));
		s.coast = arg(7) != 0;
		s.river = arg(8) != 0;
		s.wide_river = arg(8) > 1;
		s.sea = argc > 9 ? float(arg(9)) * .0174533f : 0.f;
		s.land = argc > 10 ? lie(arg(10)) : lie::rolling;
		s.cape = argc > 11 && arg(11) != 0;
		town t = make(s);
		std::string base = std::string(argv[2]) + "/" + argv[3];
		auto save = [&](std::string const& name, void const* data, size_t n) {
			std::ofstream(name, std::ios::binary).write(static_cast<char const*>(data), std::streamsize(n));
		};
		save(base + ".city", t.file.data(), t.file.size());
		save(base + "_land.raw", t.land.rgba.data(), t.land.rgba.size());
		save(base + "_town.raw", t.built.rgba.data(), t.built.rgba.size());
		save(base + "_mask.raw", t.mask.rgba.data(), t.mask.rgba.size());
		save(base + "_far.raw", t.far_land.rgba.data(), t.far_land.rgba.size());
		report r = inspect(t);
		std::printf("%s: %s, %zu corners, %zu trees, %.1f MB\n", base.c_str(), r.wrong.empty() ? "ok" : r.wrong.c_str(), r.houses, r.trees, double(t.file.size()) / 1e6);
		return r.wrong.empty() ? 0 : 1;
	}
	std::puts("city_gen_test check <first seed> <how many>\ncity_gen_test write <folder> <seed> <style> <ground> <faith> <coast> <river> [sea] [land] [cape]");
	return 2;
}
