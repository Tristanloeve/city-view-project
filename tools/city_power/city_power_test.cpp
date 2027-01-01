// Checks which look each government in the base game, Divergences of Darkness and HPM gets, and that every look can be built.
// Build: c++ -std=c++20 -I src/city tools/city_power/city_power_test.cpp src/city/city_seat.cpp src/city/city_life.cpp (needs only headers of GLEW and GLM)
#include "city_gen.hpp"
#include "city_seat.hpp"
#include <cmath>
#include <cstdio>

using namespace city_view;
using city_gen::palace_back, city_gen::palace_side, city_gen::palace_square;

// city_life.cpp, where pile's shapes are, also refers to the renderer
int32_t renderer::set_model(int32_t id, pile const&) { return id; }

int main() {
	int bad = 0;
	auto check = [&](bool good, char const* what) {
		if(!good) {
			std::printf("wrong: %s\n", what);
			++bad;
		}
	};
	struct { char const* name; char const* flag; rule by; } const known[] = { // flagType in common/governments.txt, empty where there is none
		{"proletarian_dictatorship", "communist", rule::communist}, {"presidential_dictatorship", "republic", rule::republic}, {"bourgeois_dictatorship", "republic", rule::republic},
		{"fascist_dictatorship", "fascist", rule::fascist}, {"absolute_monarchy", "monarchy", rule::crown}, {"prussian_constitutionalism", "monarchy", rule::crown}, {"hms_government", "monarchy", rule::crown},
		{"democracy in the base game", "", rule::republic}, {"democracy in the mods", "republic", rule::republic}, {"theocracy", "", rule::republic}, {"merchant_republic", "republic", rule::republic},
		{"feudal_monarchy", "monarchy", rule::crown}, {"khanate", "monarchy", rule::crown}, {"colonial_company", "", rule::republic}, {"provisional_government", "republic", rule::republic}};
	for(auto const& k : known) {
		check(rule_of(k.flag, true) == k.by, k.name);
		check(rule_of(k.flag, false) == rule::elsewhere, k.name);
	}
	check(seat_model(seat{}, power{}).corners.empty(), "a town without a seat gets one");
	seat small, full;
	small.wings = {{-10.f, -15.f, 0.f, 15.f, 12.f}}; // nothing but a house
	full.wings = {{-26.f, -58.f, 0.f, 58.f, 24.f}, {-120.f, 34.f, -20.f, 58.f, 24.f}};
	full.tower = {-26.f, 0.f, 8.f, 95.f};
	full.square = {2.f, 42.f, -50.f, 46.f};
	full.yard = {-240.f, -150.f, -42.f, 50.f};
	std::vector<seat> all{small, full};
	for(int m = 0; m < 7; ++m)
		all.push_back(town_palace(100.f, -50.f, 1.f, manner(m)));
	for(auto const& s : all)
		for(auto by : {rule::elsewhere, rule::crown, rule::republic, rule::fascist, rule::communist})
			for(int i = 0; i < 8; ++i) {
				power w;
				w.by = by;
				w.elections = i & 1;
				w.lost = i & 2;
				w.flag.known = i & 4;
				auto p = seat_model(s, w);
				bool sound = !p.corners.empty() && p.order.size() % 3 == 0;
				for(auto const& c : p.corners)
					sound &= std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) && c.y >= -20.f && c.y < 120.f * 20.f;
				for(auto o : p.order)
					sound &= o < p.corners.size();
				check(sound, "a model with corners out of place");
				if(!i)
					std::printf("look %d: %zu corners\n", int(by), p.corners.size());
			}
	for(int m = 1; m < 7; ++m) // each tradition has a look of its own until fascists or communists take over
		for(auto by : {rule::elsewhere, rule::crown, rule::republic}) {
			power w;
			w.by = by;
			check(seat_model(town_palace(0.f, 0.f, 0.f, manner(m)), w).corners.size() != seat_model(town_palace(0.f, 0.f, 0.f, manner::northern), w).corners.size(), "two traditions that look the same");
		}
	for(auto const& s : all) // nothing of an invented town's palace may reach past the ground city_gen keeps free
		if(s.square.y == 42.f && s.wings[0].x0 == -20.f)
			for(auto by : {rule::elsewhere, rule::crown, rule::republic, rule::fascist, rule::communist}) {
				power w;
				w.by = by;
				w.elections = true;
				for(auto const& c : seat_model(s, w).corners)
					if(c.x > palace_square * 20.f || c.x < -palace_back * 20.f || std::abs(c.z) > palace_side * 20.f) {
						std::printf("manner %d, look %d reaches %.1f, %.1f\n", int(s.built), int(by), double(c.x) / 20., double(-c.z) / 20.);
						check(false, "a palace larger than its ground");
						break;
					}
			}
	uint8_t dots[48 * 32 * 4] = {};
	for(int y = 0; y < 32; ++y)
		for(int x = 0; x < 48; ++x)
			dots[(y * 48 + x) * 4 + (x < 24 ? 0 : 2)] = 255;
	auto f = shrink_flag(dots, 48, 32);
	check(f.known && f.colours[0] == 0xff0000 && f.colours[23] == 0x0000ff, "a flag in the wrong colours");
	std::printf("%s\n", bad ? "FAILED" : "all good");
	return bad ? 1 : 0;
}
