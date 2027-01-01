#pragma once
// The window that tells about a building somebody has clicked in the town, and the tooltip with its name.
// Only factories so far. Another kind of building needs a kind in city_pick.hpp, a target for it in
// life::update, and its own way to fill in a "card" in city_card.cpp.
#include "dcon_generated_ids.hpp"
#include "gui_element_types.hpp"
#include "city_life.hpp"

namespace city_view {

// Each time the view opens. The renderer and the life have to stay where they are for as long as the game runs.
void show_cards(sys::state& state, ui::container_base& root, renderer const& gl, life const& doings, dcon::province_id p);
bool hide_card(sys::state& state); // false if no window was open

// True if the window took it, and the camera should not.
bool card_button(sys::state& state, int32_t button, bool down, int32_t x, int32_t y);
void card_mouse_move(sys::state& state, int32_t x, int32_t y);

} // namespace city_view
