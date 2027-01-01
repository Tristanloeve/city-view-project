#pragma once
// How far an invented town reaches with a given number of townspeople, and the other way around.
// On its own so that the generator and the life of the town can't come to disagree.
#include <algorithm>
#include <cmath>

namespace city_size {

constexpr float pi = 3.14159265f;
constexpr float smallest = 800.f, largest = 4000000.f; // townspeople. Nothing changes below and above this.
constexpr float widest = 3000.f;         // metres from the market. A town of full_grown people gets this far, then it only gets taller.
constexpr float full_grown = 2000000.f;
constexpr float edge = 3200.f;           // no streets further out than this. The detailed ground ends at 3400.
constexpr float open_density = 12000.f;  // people on a square kilometre in towns of up to this many:
constexpr float crowding_from = 100000.f; // larger ones fill up as well as spread, as Copenhagen did

inline float crowding() { // the area grows with this power of the people
	constexpr float before = crowding_from / open_density;
	static float const k = std::log(pi * widest * widest / 1000000.f / before) / std::log(full_grown / crowding_from);
	return k;
}

inline float reach_at(float people) { // metres from the market over open ground
	people = std::clamp(people, 0.f, full_grown);
	float area = std::min(people, crowding_from) / open_density;
	if(people > crowding_from)
		area *= std::pow(people / crowding_from, crowding());
	return std::sqrt(area / pi) * 1000.f;
}

inline float people_at(float reach) { // the town needs this many before it gets this far out
	float area = pi * reach * reach / 1000000.f, before = crowding_from / open_density;
	return area <= before ? area * open_density : crowding_from * std::pow(area / before, 1.f / crowding());
}

inline float outskirts(float people) { // the same with what runs further out along the roads
	return std::min(reach_at(people) * 1.2f, edge * 1.05f);
}

} // namespace city_size
