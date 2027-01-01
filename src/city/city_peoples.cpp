#include "city_peoples.hpp"
#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

namespace city_gen {

namespace {

constexpr std::pair<std::string_view, style> style_names[] = {{"northern", style::northern}, {"southern", style::southern}, {"arab", style::arab}, {"east_asian", style::east_asian}, {"indian", style::indian}, {"african", style::african}, {"new_world", style::new_world}};
constexpr std::pair<std::string_view, craft> craft_names[] = {{"nordic", craft::nordic}, {"longhouse", craft::longhouse}, {"camp", craft::camp}};
constexpr std::pair<std::string_view, faith> faith_names[] = {{"church", faith::church}, {"mosque", faith::mosque}, {"temple", faith::temple}, {"pagoda", faith::pagoda}, {"none", faith::none}};

template<typename T>
std::optional<T> look_up(std::unordered_map<std::string, T> const& m, std::string_view name) {
	auto it = m.find(std::string(name));
	return it == m.end() ? std::nullopt : std::optional<T>(it->second);
}

// Takes the line's second word as the kind and gives it to all the names after it
template<typename T, size_t N>
bool sort_in(std::vector<std::string_view> const& parts, std::pair<std::string_view, T> const (&kinds)[N], std::unordered_map<std::string, T>& into, std::string& why) {
	if(parts.size() < 3) {
		why = std::string(parts[0]) + " takes a kind and then one name or more";
		return false;
	}
	auto kind = std::find_if(std::begin(kinds), std::end(kinds), [&](auto const& k) { return k.first == parts[1]; });
	if(kind == std::end(kinds)) {
		why = "\"" + std::string(parts[1]) + "\" is not a kind of " + std::string(parts[0]);
		return false;
	}
	for(size_t i = 2; i < parts.size(); ++i) {
		if(!into.emplace(std::string(parts[i]), kind->second).second) {
			why = "\"" + std::string(parts[i]) + "\" has been mentioned before";
			return false;
		}
	}
	return true;
}

} // namespace

std::optional<style> peoples::houses_of(std::string_view culture, std::string_view group) const {
	auto own = look_up(houses, culture);
	return own ? own : look_up(houses, group);
}

craft peoples::craft_of(std::string_view culture, std::string_view group) const {
	auto own = look_up(crafts, culture);
	return (own ? own : look_up(crafts, group)).value_or(craft::usual);
}

std::optional<faith> peoples::faith_of(std::string_view religion) const {
	return look_up(faiths, religion);
}

bool read_peoples(std::string_view text, peoples& p, std::string& wrong) {
	p = peoples{};
	if(text.substr(0, 3) == "\xEF\xBB\xBF") // some editors put this first
		text.remove_prefix(3);
	for(int32_t number = 1; !text.empty(); ++number) {
		auto end = text.find('\n');
		auto line = text.substr(0, end);
		text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
		line = line.substr(0, line.find('#'));

		std::vector<std::string_view> parts;
		for(size_t at = 0; (at = line.find_first_not_of(" \t\r", at)) != std::string_view::npos;) {
			auto stop = std::min(line.size(), line.find_first_of(" \t\r", at));
			parts.push_back(line.substr(at, stop - at));
			at = stop;
		}
		if(parts.empty())
			continue;
		std::string why;
		bool good = false;
		if(parts[0] == "houses")
			good = sort_in(parts, style_names, p.houses, why);
		else if(parts[0] == "build")
			good = sort_in(parts, craft_names, p.crafts, why);
		else if(parts[0] == "faith")
			good = sort_in(parts, faith_names, p.faiths, why);
		else
			why = "a line starts with houses, build or faith, not \"" + std::string(parts[0]) + "\"";
		if(!good) {
			p = peoples{};
			wrong = "line " + std::to_string(number) + ": " + why;
			return false;
		}
	}
	return true;
}

} // namespace city_gen
