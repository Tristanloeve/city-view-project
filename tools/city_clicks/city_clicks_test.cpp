// Checks that a click on a factory finds that factory, in invented towns and in real ones, without the game
// and without a graphics card. Give it the places files of the real cities.
// Build: clang++ -std=c++20 -O1 -I src/city tools/city_clicks/city_clicks_test.cpp src/city/city_life.cpp src/city/city_gen.cpp src/city/city_places.cpp
// Needs the headers of GLEW and GLM, but links with neither.
#include "city_life.hpp"
#include "city_gen.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace city_view;

int32_t made = 0;
int32_t renderer::set_model(int32_t id, pile const&) { return id < 0 ? made++ : id; } // all that city_life asks of it

int32_t bad = 0, looked = 0;
double slowest = 0.;
void expect(bool good, std::string const& what) {
	if(!good) {
		std::printf("wrong: %s\n", what.c_str());
		++bad;
	}
}

glm::mat4 view_of(camera const& c) { // the same as in renderer::draw, in a wide picture
	float h = std::max(6.f, std::sin(c.pitch) * c.distance), back = std::cos(c.pitch) * c.distance;
	glm::vec3 mid(c.x, std::min(14.f, h * .4f), -c.y), eye(c.x - std::sin(c.heading) * back, h, -c.y + std::cos(c.heading) * back);
	return glm::perspective(.733f, 1920.f / 1080.f, std::clamp(c.distance * .015f, .8f, 40.f), 26000.f) * glm::lookAt(eye, mid, glm::vec3(0.f, 1.f, 0.f));
}
glm::dvec3 on_picture(glm::mat4 const& view, glm::vec3 spot) { // 0 to 1 from the top left, and the depth
	auto p = glm::dmat4(view) * glm::dvec4(spot, 1.);
	return {.5 + .5 * p.x / p.w, .5 - .5 * p.y / p.w, p.w};
}

void try_town(std::string const& name, layout const& l) {
	expect(!l.works.empty(), name + " has room for works");
	happenings h;
	size_t count = l.works.size() + l.yards.size();
	for(size_t i = 0; i < count; ++i) {
		workshop w;
		w.kind = i < l.yards.size() ? trade::shipyard : trade(i % 6);
		w.level = 1 + int32_t(i % 7);
		w.standing = i % 5 != 4;
		w.progress = i % 5 == 4 || i % 3 == 0 ? .5f : -1.f;
		w.id = 100 + int32_t(i);
		h.works.push_back(w);
	}
	renderer gl;
	life doings;
	look town;
	doings.move_to(l);
	doings.settle(town, h);
	doings.update(gl, town, h, .01f);
	expect(doings.targets.size() == count, name + " has a target for each factory");

	for(auto const& t : doings.targets) {
		auto base = (t.body->low + t.body->high) * .5f;
		base.y = t.body->low.y;
		auto spot = glm::vec3(t.where * glm::vec4(base, 1.f));
		for(float distance : {90.f, 400.f, 1500.f, 3600.f})
			for(float pitch : {.2f, .6f, 1.4f})
				for(int32_t k = 0; k < 8; ++k) {
					auto view = view_of(camera{spot.x + 20.f, -spot.z - 10.f, distance, float(k) * .785f, pitch});
					auto at = on_picture(view, spot);
					auto from = std::chrono::steady_clock::now();
					auto got = target_at(doings.targets, view, at.x, at.y);
					slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
					++looked;
					if(!got) {
						expect(false, name + ": nothing found at factory " + std::to_string(t.id));
						continue;
					}
					if(!got->same(t)) { // only right if the other one stands in front
						auto line = sight_through(view, at.x, at.y);
						auto reach = [&](target const& q) {
							auto into = glm::inverse(glm::dmat4(q.where));
							return meets(*q.body, glm::dvec3(into * glm::dvec4(line.from, 1.)), glm::dvec3(into * glm::dvec4(line.along, 0.)));
						};
						double other = reach(*got), own = reach(t);
						expect(pitch < 1.f && other >= 0. && own >= 0. && other <= own, name + ": factory " + std::to_string(got->id) + " found instead of " + std::to_string(t.id));
					}
				}
	}

	// between the factories there is nothing to click
	auto above = view_of(camera{0.f, 0.f, 5200.f, 0.f, 1.45f});
	int32_t empty = 0;
	for(int32_t i = -12; i <= 12; ++i)
		for(int32_t j = -12; j <= 12; ++j) {
			glm::vec3 spot(float(i) * 120.f, 0.f, float(j) * 120.f);
			bool clear = true;
			for(auto const& t : doings.targets)
				clear &= glm::distance(glm::vec3(t.where[3]), spot) > 190.f;
			auto at = on_picture(above, spot);
			if(!clear || at.x < 0. || at.x > 1. || at.y < 0. || at.y > 1.)
				continue;
			++empty;
			expect(!target_at(doings.targets, above, at.x, at.y), name + ": something found where there is nothing");
		}
	expect(empty > 50, name + " has open ground to try");

	expect(!target_at(doings.targets, view_of(camera{0.f, 0.f, 400.f, 0.f, .07f}), .5, .01), name + ": nothing in the sky");
	doings.move_to(l);
	expect(doings.targets.empty(), "another town starts without targets");
}

int main(int argc, char** argv) {
	for(uint32_t seed = 1; seed <= 12; ++seed) {
		city_gen::site s;
		s.seed = seed;
		s.houses = city_gen::style(seed % 7);
		s.coast = seed % 2 == 0;
		s.sea = float(seed);
		s.river = seed % 3 == 0;
		auto t = city_gen::make(s);
		auto spots = [](std::vector<city_gen::place> const& from) {
			std::vector<spot> r;
			for(auto const& q : from)
				r.push_back(spot{q.x, q.y, q.turn});
			return r;
		};
		layout l;
		l.works = spots(t.places.works);
		l.yards = spots(t.places.yards);
		l.sprawling = true;
		try_town("invented town " + std::to_string(seed), l);
	}
	for(int32_t i = 1; i < argc; ++i) {
		std::ifstream in(argv[i], std::ios::binary);
		std::string text((std::istreambuf_iterator<char>(in)), {}), wrong;
		layout l;
		expect(read_places(text, l, wrong), std::string(argv[i]) + " can be read " + wrong);
		try_town(argv[i], l);
	}
	std::printf("%d looks, the slowest took %.2f ms\n%s\n", looked, slowest, bad ? "FAILED" : "all good");
	return bad ? 1 : 0;
}
