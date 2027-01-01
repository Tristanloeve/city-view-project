#pragma once
// The landmarks a flavour pack can ask for, as models for the renderer
#include "city_flavour.hpp"
#include "city_gl.hpp"

namespace city_view {

// The front looks east in the model's own frame
void raise_landmark(pile& p, city_flavour::landmark what);

struct chimney_top { // in the model's own frame
	float x, y, up, size, kind; // kind as for a puff
};
std::vector<chimney_top> smoke_of(city_flavour::landmark what);

} // namespace city_view
