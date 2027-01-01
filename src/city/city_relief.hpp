#pragma once
// The lie of the land around a town: how high the ground is at each spot. The town generator, the
// renderer and the things the game puts in a town all ask here, so they agree to the centimetre.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace city_land {

constexpr float fine_half = 3400.f; // the detailed ground
constexpr int32_t fine_cells = 256;
constexpr float fine_step = 2.f * fine_half / float(fine_cells);
constexpr int32_t coarser = 8; // fine cells along one wide cell
constexpr float wide_step = fine_step * float(coarser);
constexpr int32_t wide_cells = fine_cells / coarser + 2 * 31;
constexpr float wide_half = wide_step * float(wide_cells) * .5f; // beyond this the land is flat

struct relief { // metres above the water. Empty means flat land everywhere.
	std::vector<float> fine, wide; // corners of the cells, rows from north to south

	bool empty() const {
		return fine.empty();
	}
	float at(float x, float y) const { // metres east and north of the middle
		if(fine.empty())
			return 0.f;
		float far_out = std::max(std::abs(x), std::abs(y));
		if(far_out <= fine_half)
			return within(fine, fine_cells, fine_half, x, y);
		return far_out < wide_half ? within(wide, wide_cells, wide_half, x, y) : 0.f;
	}

private:
	// every cell is two flat triangles, split from its north-western to its south-eastern corner, as they are drawn
	static float within(std::vector<float> const& h, int32_t cells, float half, float x, float y) {
		float u = (x + half) / (2.f * half) * float(cells), v = (half - y) / (2.f * half) * float(cells);
		int32_t i = std::clamp(int32_t(u), 0, cells - 1), j = std::clamp(int32_t(v), 0, cells - 1);
		u -= float(i);
		v -= float(j);
		auto k = size_t(j) * size_t(cells + 1) + size_t(i);
		float a = h[k], b = h[k + 1], c = h[k + size_t(cells) + 1], d = h[k + size_t(cells) + 2];
		return u > v ? a + u * (b - a) + v * (d - b) : a + v * (c - a) + u * (d - c);
	}
};

} // namespace city_land
