#pragma once
// What a town sounds like. "listen" turns the same facts the picture is made from into volumes, and
// "sounds" mixes the recordings in assets/city/sound accordingly. Knows nothing about the game state.
#include "city_gen.hpp"
#include "city_life.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace city_view {

enum class bed : uint8_t { market, birds, waves, looms, engines, hammers, saws, fire, wind, count }; // these go on and on
enum class cue : uint8_t { bells, call, gong, handbell, cart, gulls, ship_bell, ship_whistle, train, cannon, muskets, cheer, count }; // these come now and then

struct loudness {
	float volume = 0.f; // 0 to 1
	float pan = 0.f;    // -1 left, 1 right
};
struct mixture {
	loudness beds[size_t(bed::count)];
	loudness cues[size_t(cue::count)];
	float every[size_t(cue::count)] = {}; // seconds from one to the next on average, 0 for never

	loudness& operator[](bed b) { return beds[size_t(b)]; }
	loudness& operator[](cue c) { return cues[size_t(c)]; }
	loudness const& operator[](bed b) const { return beds[size_t(b)]; }
	loudness const& operator[](cue c) const { return cues[size_t(c)]; }
};

bool troubled(happenings const& h); // enemies or rebels are about
mixture listen(happenings const& h, look const& l, layout const& here, camera const& c, city_gen::faith belief);

class sounds {
public:
	// Hands over a file from assets/city/sound, or nothing if it isn't there
	using reader = std::function<std::vector<char>(std::string const& name)>;

	sounds();
	~sounds();
	void arrive(city_gen::faith belief); // the view opens
	void leave();                        // and closes
	// Each frame. Falls silent by itself when these stop coming. Volume is from 0 to 1, as it should reach the speakers.
	void update(happenings const& h, look const& l, layout const& here, camera const& c, float volume, float dt, reader const& read);

	// Without a sound card, for trying it outside the game
	void unplug();
	bool loaded();
	void mix(float* out, size_t frames); // two channels, 48,000 a second

private:
	struct works;
	std::unique_ptr<works> w;
};

} // namespace city_view
