// Reads the peoples file the way the game does, without starting it, and looks up some names.
//   city_peoples_test <file>
// Build: c++ -std=c++20 -O2 -I src/city tools/city_peoples/city_peoples_test.cpp src/city/city_peoples.cpp
#include "city_peoples.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace city_gen;

int main(int argc, char** argv) {
	int bad = 0;
	auto check = [&](bool good, char const* what) {
		if(!good) {
			std::printf("wrong: %s\n", what);
			++bad;
		}
	};
	peoples p;
	std::string wrong;
	// files that must be turned down
	for(auto text : {"houses", "houses northern", "houses gothic german", "faith mosque", "faith northern sunni", "build gothic german", "build camp", "roofs flat arab", "houses arab arab arab", "faith church coptic\nfaith none coptic"}) {
		check(!read_peoples(text, p, wrong) && p.houses.empty() && p.crafts.empty() && p.faiths.empty(), text);
	}
	check(read_peoples("\xEF\xBB\xBF# remark\r\n\r\nhouses arab semitic # more\r\nhouses african nubian\r\nfaith none coptic", p, wrong), "a good file was turned down");
	check(p.houses_of("misri", "semitic") == style::arab, "a culture takes after its group");
	check(p.houses_of("nubian", "semitic") == style::african, "a culture goes before its group");
	check(read_peoples("build camp plains\nbuild longhouse iroquois", p, wrong) && p.craft_of("iroquois", "plains") == craft::longhouse && p.craft_of("sioux", "plains") == craft::camp && p.craft_of("danish", "scandinavian") == craft::usual, "a way of their own");
	check(!p.houses_of("danish", "scandinavian") && !p.faith_of("semitic"), "unknown names stay unknown");

	if(argc != 2) {
		std::puts("city_peoples_test <file>");
		return 2;
	}
	std::ifstream f(argv[1], std::ios::binary);
	std::string text{std::istreambuf_iterator<char>(f), {}};
	if(!f || !read_peoples(text, p, wrong)) {
		std::printf("%s: %s\n", argv[1], f ? wrong.c_str() : "could not be opened");
		return 1;
	}
	struct { char const *culture, *group; style is; } const known[] = {
		{"danish", "scandinavian", style::northern}, {"mashriqi", "arab", style::arab}, {"beifaren", "east_asian", style::east_asian}, {"bengali", "south_asian", style::indian}, // base game
		{"mashriqi", "semitic", style::arab}, {"beifaren", "chinese", style::east_asian}, {"tamil", "dravidian", style::indian}, {"javan", "austronesian", style::east_asian}, {"maori", "austronesian", style::african}, {"nahua", "mesoandean", style::southern}, // Divergences of Darkness
		{"bengali", "indo_iranian", style::indian}, {"japanese", "far_east_asian", style::east_asian}, {"chechen", "caucasian", style::arab}, {"finnish", "finnougric", style::northern}}; // HPM
	for(auto const& k : known)
		check(p.houses_of(k.culture, k.group) == k.is, k.culture);
	check(p.craft_of("iroquois", "native_north_american") == craft::longhouse && p.craft_of("cherokee", "native_north_american") == craft::usual, "longhouses for the Iroquois alone");
	check(p.faith_of("zaydi") == faith::mosque && p.faith_of("inti") == faith::temple && p.faith_of("protestant") == faith::church, "religions");
	std::printf("%zu peoples, %zu religions, %d wrong\n", p.houses.size(), p.faiths.size(), bad);
	return bad ? 1 : 0;
}
