#pragma once
// Which way of building and which house of worship belong to the names a game or a mod uses.
// Read from assets/city/peoples.txt, so another mod needs new words there and no code.
#include "city_gen.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace city_gen {

struct peoples {
	std::unordered_map<std::string, style> houses; // by culture or culture group
	std::unordered_map<std::string, craft> crafts; // by culture or culture group, only those with a way of their own
	std::unordered_map<std::string, faith> faiths; // by religion

	std::optional<style> houses_of(std::string_view culture, std::string_view group) const; // the culture goes first
	craft craft_of(std::string_view culture, std::string_view group) const; // "usual" if the file says nothing
	std::optional<faith> faith_of(std::string_view religion) const;
};

// If the file can't be read, "wrong" says why and p is left empty
bool read_peoples(std::string_view text, peoples& p, std::string& wrong);

} // namespace city_gen
