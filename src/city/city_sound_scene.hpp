#pragma once
// Connects the sounds of a town to the game: its volume settings and its files
#include "city_sound.hpp"

namespace sys {
struct state;
}

namespace city_view {

void hear(sys::state& state, sounds& s, happenings const& h, look const& l, layout const& here, camera const& c, float dt);

} // namespace city_view
