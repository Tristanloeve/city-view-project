#include "city_sound_scene.hpp"
#include "simple_fs.hpp"
#include "sound.hpp"
#include "system_state.hpp"
#include <cmath>

namespace city_view {

void hear(sys::state& state, sounds& s, happenings const& h, look const& l, layout const& here, camera const& c, float dt) {
	float v = state.user_settings.master_volume * state.user_settings.effects_volume;
	if(!state.sound_ptr || state.sound_ptr->global_pause) // another window has the keyboard
		v = 0.f;
	// The slider works as it does for the game's own sounds on Windows: 45 dB from one end to the other
	float volume = v > 0.f ? std::pow(10.f, (v - 1.f) * 45.f / 20.f) : 0.f;
	s.update(h, l, here, c, volume, dt, [&](std::string const& name) {
		auto folder = simple_fs::get_root(state.common_fs);
		for(auto next : {NATIVE("assets"), NATIVE("city"), NATIVE("sound")})
			folder = simple_fs::open_directory(folder, next);
		std::vector<char> r;
		if(auto f = simple_fs::open_file(folder, simple_fs::utf8_to_native(name))) {
			auto all = simple_fs::view_contents(*f);
			r.assign(all.data, all.data + all.file_size);
		} else
			state.console_log("City view: " + name + " is missing from assets/city/sound");
		return r;
	});
}

} // namespace city_view
