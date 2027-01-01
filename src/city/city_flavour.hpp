#pragma once
// Flavour packs: what sets the invented towns of one country apart. A pack is a text file in
// assets/city/flavour that gives peoples their own way of building, and gives single provinces
// landmarks and names. Knows nothing about the game state. The format is in docs/city_view.md.
#include "city_gen.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace city_flavour {

enum class landmark : uint8_t { cathedral, stave_church, citadel, lighthouse, fishing_huts, trading_post, longhouse, grain_elevator, mine, longship_hall };

struct landmark_facts {
	std::string_view word;      // what it is called in a pack
	city_gen::standing where;
	float room;                 // metres from its middle that have to be free
	float height;               // for the name that hangs over it
};
landmark_facts const& facts_of(landmark l);

struct wanted {
	landmark what = landmark::cathedral;
	float people = 0.f;         // townspeople it takes before it is built
	std::string name;           // may be empty
};

struct town {
	std::string market, harbour; // names, may be empty
	std::optional<city_gen::ground> land; // where the game's own word for the terrain says too little
	std::vector<wanted> landmarks;
};

struct pack {
	std::string needs;          // the pack is only used in a game that has this culture
	std::unordered_map<std::string, city_gen::craft> crafts; // by culture
	std::unordered_map<int32_t, town> towns; // by the province id of the game files
};

// If the file can't be read, "wrong" says why and p is left empty
bool read_pack(std::string_view text, pack& p, std::string& wrong);

} // namespace city_flavour
