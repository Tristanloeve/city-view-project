#pragma once
// Invents a town for a province that has no town file of its own. Knows nothing about the game
// state or the graphics: it gets a short description of the place and hands back the same bytes
// and the same four pictures that a baked town would have had. The same site always gives the
// same town, so nothing has to be saved.
#include <cstdint>
#include <vector>
#include "city_relief.hpp"

namespace city_gen {

enum class style : uint8_t { northern, southern, arab, east_asian, indian, african, new_world };
enum class ground : uint8_t { fields, forest, dry, desert, arctic, jungle, marsh };
enum class faith : uint8_t { church, mosque, temple, pagoda, none };

enum class lie : uint8_t { plain, rolling, hilly, mountain };

// The outline a town grows into. What the map says about the province decides which are possible,
// and the seed picks one of those.
enum class form : uint8_t {
	market,     // round or a little oval, around its market
	crossroads, // a star along the roads
	fortress,   // planned by engineers, with streets like a wheel and a large parade ground
	villages,   // several villages that grow together
	harbour,    // around a bay
	waterfront, // a long strip along an open shore
	cape,       // on a point with the sea on three sides
	bridge,     // two towns, one on each bank
	bend,       // inside a loop of the river
	riverside,  // a long strip along the river
	castle,     // at the foot of a hill with a castle
	valley      // squeezed in between mountains
};
constexpr int32_t forms = 12;

struct site {
	uint32_t seed = 0;
	style houses = style::northern;
	ground soil = ground::fields;
	faith belief = faith::church;
	bool coast = false;
	float sea = 0.f; // where the sea lies: radians clockwise from north
	bool river = false;
	bool wide_river = false;
	lie land = lie::rolling;
	bool cape = false; // sea on more than one side
};

form form_of(site const& s);

struct picture {
	std::vector<uint8_t> rgba; // 4 channels, first row is north
	int32_t size = 0;
};

struct place { // metres east and north of the market, and a direction counter-clockwise from east
	float x = 0.f, y = 0.f, turn = 0.f;
	float distant = 0.f; // for camps: how far the town has to reach before it gets here
};

// Ground kept free for what the game puts in a town: works, railways, ships, camps and forts
struct plan {
	std::vector<place> works;     // nearest first
	std::vector<place> yards;     // on the shore, facing inland
	std::vector<place> quay;      // ships along the shore, facing along it
	std::vector<place> navy, anchorage, blockade;
	std::vector<place> bastions;  // on the wall, facing out
	std::vector<place> outworks;  // in front of the wall, facing out
	std::vector<place> fires;     // among the houses, nearest first
	std::vector<place> posts;     // open spots at the market and the gates, for guards
	std::vector<place> friends, foes; // camping ground, nearest first
	std::vector<std::vector<place>> rails; // from the station outwards
	std::vector<place> lane;      // where ships sail by
	place seat;                   // level ground in the middle of town, 70 metres to each side, with its back to seat.turn. Houses stand there unless somebody clears it.
	place castle;                 // on its hill, only where the shape is form::castle
	std::vector<place> lamps;     // along the streets
	float wall_top = 0.f;
	bool ramparts = false;        // earth rather than stone
};

struct town {
	std::vector<char> file; // what a .city file holds
	picture land, built, mask, far_land;
	plan places;
	form shape = form::market;
	city_land::relief hills;
};

float reach_of(float people); // how far out a town of this size has houses

town make(site const& s);

// Generated towns use the "year" of the town file as a scale of size:
// every building carries the number of townspeople it takes before it is built.
float year_of(float people);

} // namespace city_gen
