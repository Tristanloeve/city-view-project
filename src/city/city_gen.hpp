#pragma once
// Invents a town for a province that has no town file of its own. Knows nothing about the game
// state or the graphics: it gets a short description of the place and hands back the same bytes
// and the same four pictures that a baked town would have had. The same site always gives the
// same town, so nothing has to be saved.
#include <cstdint>
#include <optional>
#include <vector>

namespace city_gen {

enum class style : uint8_t { northern, southern, arab, east_asian, indian, african, new_world };
enum class ground : uint8_t { fields, forest, dry, desert, arctic, jungle, marsh };
enum class faith : uint8_t { church, mosque, temple, pagoda, none };


// What a flavour pack may say about a place: a way of building that is none of the seven above,
// and landmarks that need a spot of their own.
enum class craft : uint8_t { usual, nordic, longhouse, camp };
enum class standing : uint8_t { town, edge, shore }; // among the houses, outside the wall, or at the sea (the edge where there is none)
struct errand {
	standing where = standing::town;
	float room = 20.f; // metres from its middle to keep free
};

struct site {
	uint32_t seed = 0;
	style houses = style::northern;
	ground soil = ground::fields;
	faith belief = faith::church;
	bool coast = false;
	float sea = 0.f; // where the sea lies: radians clockwise from north
	bool river = false;
	bool wide_river = false;
	craft manner = craft::usual;
	std::vector<errand> errands;
};

struct picture {
	std::vector<uint8_t> rgba; // 4 channels, first row is north
	int32_t size = 0;
};

struct place { // metres east and north of the market, and a direction counter-clockwise from east
	float x = 0.f, y = 0.f, turn = 0.f;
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
	std::vector<std::optional<place>> landmarks; // one for each errand, facing the market or the sea; nothing where there was no room
	std::vector<place> lamps;     // along the streets
	float wall_top = 0.f;
	bool ramparts = false;        // earth rather than stone
};

struct town {
	std::vector<char> file; // what a .city file holds
	picture land, built, mask, far_land;
	plan places;
};

float reach_of(float people); // how far out a town of this size has houses

town make(site const& s);

// Generated towns use the "year" of the town file as a scale of size:
// every building carries the number of townspeople it takes before it is built.
float year_of(float people);

} // namespace city_gen
