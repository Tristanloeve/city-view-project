#pragma once
// The building a country is ruled from. It stands in one place and keeps its shape, and the
// government changes its tower, walls, flags and square. Knows nothing about the game state.
#include "city_gl.hpp"
#include <array>
#include <string_view>

namespace city_view {

// Where it stands and how large it is, read from a city's places file. Everything but the first three numbers
// is measured from the middle of the front: x out over the square, y to the left when looking out.
// The tradition its builders follow, in the order of city_gen::style
enum class manner : uint8_t { northern, southern, arab, east_asian, indian, african, new_world };

struct seat {
	struct wing {
		float x0, y0, x1, y1, height;
	};
	float x = 0.f, y = 0.f, turn = 0.f; // the foot of the front, and the way it faces
	std::vector<wing> wings;            // the first one has the front
	glm::vec4 tower = glm::vec4(0.f);   // x, y, half its width and its full height
	glm::vec4 square = glm::vec4(0.f);  // in front: nearest and farthest x, smallest and largest y
	manner built = manner::northern;
	glm::vec4 yard = glm::vec4(0.f);    // behind, in the same way; all zero where there is none

	bool stands() const {
		return !wings.empty();
	}
};

enum class rule : uint8_t {
	elsewhere, // the country is ruled from another town
	crown,
	republic,
	fascist,
	communist
};

struct flag_picture { // a real flag in few colours, top row first
	static constexpr int32_t w = 24, h = 16;
	std::array<uint32_t, size_t(w * h)> colours = {};
	bool known = false;
	bool operator==(flag_picture const&) const = default;
};

// From a picture in RGBA with its top row first
flag_picture shrink_flag(uint8_t const* rgba, int32_t w, int32_t h);

struct power {
	rule by = rule::elsewhere;
	bool elections = false; // people gather on the square, otherwise soldiers hold it
	bool lost = false;      // held by an enemy or by rebels
	uint32_t colour = 0xc8102e;
	flag_picture flag;
	bool operator==(power const&) const = default;
};

// The palace of an invented town, on the ground city_gen keeps free for one
seat town_palace(float x, float y, float turn, manner built);

// What a government looks like, from the kind of flag the game's files give it and whether this town is the capital
rule rule_of(std::string_view flag_type, bool capital);

pile seat_model(seat const& s, power const& p);

} // namespace city_view
