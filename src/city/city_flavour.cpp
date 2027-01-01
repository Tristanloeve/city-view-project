#include "city_flavour.hpp"
#include <algorithm>
#include <charconv>
#include <iterator>
#include <utility>

namespace city_flavour {

namespace {

using city_gen::craft;
using city_gen::ground;
using city_gen::standing;

// in the order of the enum
constexpr landmark_facts facts[] = {
	{"cathedral", standing::town, 36.f, 76.f},
	{"stave_church", standing::town, 17.f, 30.f},
	{"citadel", standing::edge, 76.f, 24.f},
	{"lighthouse", standing::shore, 16.f, 38.f},
	{"fishing_huts", standing::shore, 34.f, 12.f},
	{"trading_post", standing::town, 38.f, 16.f},
	{"longhouse", standing::town, 27.f, 13.f},
	{"grain_elevator", standing::shore, 30.f, 42.f},
	{"mine", standing::edge, 38.f, 34.f},
	{"longship_hall", standing::town, 24.f, 20.f}};
static_assert(std::size(facts) == size_t(landmark::longship_hall) + 1);

constexpr std::pair<std::string_view, craft> crafts[] = {{"nordic", craft::nordic}, {"longhouse", craft::longhouse}, {"camp", craft::camp}};
constexpr std::pair<std::string_view, ground> grounds[] = {{"fields", ground::fields}, {"forest", ground::forest}, {"dry", ground::dry}, {"desert", ground::desert}, {"arctic", ground::arctic}, {"jungle", ground::jungle}, {"marsh", ground::marsh}};

bool number(std::string_view s, int32_t& n) {
	auto r = std::from_chars(s.data(), s.data() + s.size(), n);
	return r.ec == std::errc{} && r.ptr == s.data() + s.size() && n >= 0;
}

} // namespace

landmark_facts const& facts_of(landmark l) {
	return facts[size_t(l)];
}

// One thing per line: a word and then what belongs to it. Lines after "town" are about that town. Everything after # is a remark.
bool read_pack(std::string_view text, pack& p, std::string& wrong) {
	p = pack{};
	if(text.substr(0, 3) == "\xEF\xBB\xBF") // some editors put this first
		text.remove_prefix(3);
	town* here = nullptr;
	for(int32_t line_number = 1; !text.empty(); ++line_number) {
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
		auto rest = [&](size_t from) { // a name may hold spaces, so it runs to the end of the line
			return from < parts.size() ? std::string(parts[from].data(), parts.back().data() + parts.back().size()) : std::string{};
		};
		auto word = parts[0];
		std::string why;
		if(word == "needs") {
			if(parts.size() != 2 || !p.needs.empty())
				why = "needs takes one culture, and stands in the file once";
			else
				p.needs = parts[1];
		} else if(word == "build") {
			auto way = std::find_if(std::begin(crafts), std::end(crafts), [&](auto const& c) { return parts.size() > 1 && c.first == parts[1]; });
			if(way == std::end(crafts) || parts.size() < 3)
				why = "build takes nordic, longhouse or camp, and then one culture or more";
			for(size_t i = 2; why.empty() && i < parts.size(); ++i)
				if(!p.crafts.emplace(std::string(parts[i]), way->second).second)
					why = "\"" + std::string(parts[i]) + "\" has been mentioned before";
		} else if(word == "town") {
			int32_t id = 0;
			if(parts.size() != 2 || !number(parts[1], id) || id == 0)
				why = "town takes the number of a province";
			else if(auto added = p.towns.emplace(id, town{}); added.second)
				here = &added.first->second; // stays where it is when more towns are added
			else
				why = "town " + std::string(parts[1]) + " has been mentioned before";
		} else if(word == "market" || word == "harbour" || word == "land" || word == "landmark") {
			if(!here)
				why = std::string(word) + " has to come after a town";
			else if(word == "market" || word == "harbour") {
				auto& name = word == "market" ? here->market : here->harbour;
				if(parts.size() < 2 || !name.empty())
					why = std::string(word) + " takes a name, and a town has one of them";
				else
					name = rest(1);
			} else if(word == "land") {
				auto g = std::find_if(std::begin(grounds), std::end(grounds), [&](auto const& c) { return parts.size() == 2 && c.first == parts[1]; });
				if(g == std::end(grounds))
					why = "land takes fields, forest, dry, desert, arctic, jungle or marsh";
				else
					here->land = g->second;
			} else {
				wanted w;
				int32_t people = 0;
				auto f = std::find_if(std::begin(facts), std::end(facts), [&](auto const& c) { return parts.size() > 1 && c.word == parts[1]; });
				if(f == std::end(facts))
					why = "\"" + (parts.size() > 1 ? std::string(parts[1]) : std::string{}) + "\" is not a landmark";
				else if(parts.size() < 3 || !number(parts[2], people))
					why = "landmark takes a kind, a number of townspeople, and then a name or nothing";
				else {
					w.what = landmark(f - std::begin(facts));
					w.people = float(people);
					w.name = rest(3);
					here->landmarks.push_back(std::move(w));
				}
			}
		} else
			why = "\"" + std::string(word) + "\" is not something a pack can have";
		if(!why.empty()) {
			p = pack{};
			wrong = "line " + std::to_string(line_number) + ": " + why;
			return false;
		}
	}
	if(p.needs.empty()) { // provinces have the same numbers in every mod, so the names could end up in the wrong world
		p = pack{};
		wrong = "no line with needs, so it could turn up in the wrong game";
		return false;
	}
	return true;
}

} // namespace city_flavour
