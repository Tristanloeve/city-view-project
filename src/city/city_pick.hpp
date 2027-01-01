#pragma once
// Finds the thing under the mouse among those the game has put in the town.
// Knows nothing about the game state or the interface. Only headers, so that a test needs no graphics card.
#include "city_gl.hpp"
#include <algorithm>
#include <cmath>

namespace city_view {

struct solid { // what a model looks like to the mouse, in the frame of the model and in metres
	std::vector<glm::vec3> corners; // three for each triangle
	glm::vec3 low = glm::vec3(0.f), high = glm::vec3(0.f);
};

inline solid solid_of(pile const& p) {
	solid s;
	s.corners.reserve(p.order.size());
	for(auto i : p.order) {
		auto q = glm::vec3(p.corners[i].x, p.corners[i].y, p.corners[i].z) * .05f; // as the shader does it
		s.low = s.corners.empty() ? q : glm::min(s.low, q);
		s.high = s.corners.empty() ? q : glm::max(s.high, q);
		s.corners.push_back(q);
	}
	return s;
}

struct target { // something that can be clicked
	enum class kind : uint8_t { works } what = kind::works; // the fort, the naval base and the railway can follow
	int32_t id = 0;                                         // whatever city_scene needs to find it again in the game
	glm::mat4 where = glm::mat4(1.f);
	solid const* body = nullptr;

	bool same(target const& o) const {
		return what == o.what && id == o.id;
	}
};

struct sight { // a line from the eye
	glm::dvec3 from, along;
};

// x and y go from 0 to 1 from the top left of the picture
inline sight sight_through(glm::mat4 const& view, double x, double y) {
	auto back = glm::inverse(glm::dmat4(view));
	auto at = [&](double depth) {
		auto p = back * glm::dvec4(x * 2. - 1., 1. - y * 2., depth, 1.);
		return glm::dvec3(p) / p.w;
	};
	auto a = at(-1.), b = at(.99);
	return sight{a, glm::normalize(b - a)};
}

// How far along the line it meets the thing, below 0 if it doesn't. The ground a thing stands on counts as part of it,
// so nobody has to aim between two chimneys.
inline double meets(solid const& s, glm::dvec3 from, glm::dvec3 along) {
	double in = 0., out = 1e12;
	for(int32_t k = 0; k < 3; ++k) {
		if(std::abs(along[k]) < 1e-12) {
			if(from[k] < double(s.low[k]) || from[k] > double(s.high[k]))
				return -1.;
			continue;
		}
		double a = (double(s.low[k]) - from[k]) / along[k], b = (double(s.high[k]) - from[k]) / along[k];
		in = std::max(in, std::min(a, b));
		out = std::min(out, std::max(a, b));
	}
	if(in > out)
		return -1.;
	double best = -1.;
	if(along.y < 0. && std::abs(from.y + along.y * out - double(s.low.y)) < .01) // leaves the box through its floor
		best = out;
	for(size_t i = 0; i + 2 < s.corners.size(); i += 3) {
		glm::dvec3 a(s.corners[i]), ab = glm::dvec3(s.corners[i + 1]) - a, ac = glm::dvec3(s.corners[i + 2]) - a;
		auto p = glm::cross(along, ac);
		double det = glm::dot(ab, p);
		if(std::abs(det) < 1e-12)
			continue;
		auto t = from - a;
		double u = glm::dot(t, p) / det;
		auto q = glm::cross(t, ab);
		double v = glm::dot(along, q) / det, d = glm::dot(ac, q) / det;
		if(u >= 0. && v >= 0. && u + v <= 1. && d > 0. && (best < 0. || d < best))
			best = d;
	}
	return best;
}

// The nearest one, or nothing. Houses that stand in front are not in the list, and so don't count.
inline target const* target_at(std::vector<target> const& all, glm::mat4 const& view, double x, double y) {
	if(all.empty())
		return nullptr;
	auto line = sight_through(view, x, y);
	target const* found = nullptr;
	double best = 0.;
	for(auto const& t : all) {
		if(!t.body || t.body->corners.empty())
			continue;
		auto into = glm::inverse(glm::dmat4(t.where)); // lengths along the line stay comparable, as it isn't normalised anew
		double d = meets(*t.body, glm::dvec3(into * glm::dvec4(line.from, 1.)), glm::dvec3(into * glm::dvec4(line.along, 0.)));
		if(d >= 0. && (!found || d < best)) {
			found = &t;
			best = d;
		}
	}
	return found;
}

} // namespace city_view
