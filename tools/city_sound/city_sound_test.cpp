// Checks when a town makes which sound, without the game, and writes some towns to .wav files to listen to.
//   city_sound_test check <folder with the sounds>
//   city_sound_test write <folder with the sounds> <folder to write to>
#include "city_sound.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>

using namespace city_view;
using city_gen::faith;

static int wrong = 0;
static void check(bool ok, char const* what) {
	if(!ok) {
		std::printf("WRONG: %s\n", what);
		++wrong;
	}
}

static layout port() {
	layout l;
	for(int i = 0; i < 8; ++i)
		l.works.push_back(spot{-500.f - 90.f * float(i), 300.f, 0.f});
	l.yards = {spot{900.f, 200.f, 0.f}};
	l.quay = {spot{700.f, 0.f, 1.57f}, spot{700.f, 90.f, 1.57f}};
	l.blockade = {spot{2200.f, 0.f, 0.f}};
	l.fires = {spot{150.f, 100.f, 0.f}, spot{-200.f, -80.f, 0.f}, spot{60.f, -260.f, 0.f}, spot{-90.f, 220.f, 0.f}};
	l.foes = {spot{0.f, 1700.f, 0.f}};
	l.rails = {{{-300.f, -500.f}, {-1500.f, -900.f}}};
	return l;
}

static camera above(float x = 0.f, float y = 0.f, float distance = 300.f, float heading = 0.f) {
	camera c;
	c.x = x;
	c.y = y;
	c.distance = distance;
	c.heading = heading;
	return c;
}

static sounds::reader from_folder(std::string folder) {
	return [folder](std::string const& name) {
		std::ifstream f(folder + "/" + name, std::ios::binary);
		if(!f)
			std::printf("%s is missing\n", name.c_str());
		return std::vector<char>(std::istreambuf_iterator<char>(f), {});
	};
}

static void rules() {
	auto here = port();
	look day;
	day.hour = 1;
	look night;
	night.hour = 3;
	happenings peace;
	peace.works = {workshop{trade::mill, 3}, workshop{trade::timber, 1}, workshop{trade::shipyard, 2}};
	peace.rail = 1;
	peace.port = 1;
	auto every = [](mixture const& m, cue q) { return m.every[size_t(q)]; };

	struct {
		faith belief;
		cue own;
	} const houses[] = {{faith::church, cue::bells}, {faith::mosque, cue::call}, {faith::pagoda, cue::gong}, {faith::temple, cue::handbell}, {faith::none, cue::count}};
	for(auto const& b : houses) {
		auto m = listen(peace, day, here, above(), b.belief);
		for(auto q : {cue::bells, cue::call, cue::gong, cue::handbell})
			check((every(m, q) > 0.f) == (q == b.own), "each religion has its own sound and no other");
	}

	auto m = listen(peace, day, here, above(), faith::church);
	check(m[bed::market].volume > .2f && every(m, cue::cart) > 0.f, "a town in peace is alive");
	check(every(m, cue::cannon) <= 0.f && every(m, cue::muskets) <= 0.f && m[bed::fire].volume <= 0.f, "no war in peace");
	check(every(m, cue::ship_bell) > 0.f && every(m, cue::ship_whistle) <= 0.f, "sailing ships have no steam whistle");
	check(every(m, cue::train) > 0.f, "a railway is heard");
	check(listen(peace, night, here, above(), faith::church)[bed::market].volume < m[bed::market].volume * .3f, "the night is quiet");

	auto siege = peace;
	siege.foes = 4;
	siege.siege = .5f;
	auto s = listen(siege, day, here, above(), faith::church);
	check(every(s, cue::bells) <= 0.f && s[bed::market].volume < m[bed::market].volume * .3f && every(s, cue::train) <= 0.f, "silence under siege");
	check(every(s, cue::cannon) > 0.f && s[cue::cannon].volume > .2f && s[bed::fire].volume > 0.f, "guns under siege");
	check(!troubled(peace) && troubled(siege), "trouble");

	auto shut = peace;
	shut.blockaded = true;
	shut.steam = 1.f;
	auto b = listen(shut, day, here, above(), faith::church);
	check(every(b, cue::ship_bell) <= 0.f && every(b, cue::ship_whistle) <= 0.f, "no ships leave under blockade");
	shut.blockaded = false;
	check(every(listen(shut, day, here, above(), faith::church), cue::ship_whistle) > 0.f, "steamers whistle");

	check(m[bed::looms].volume > 0.f && m[bed::saws].volume > 0.f && m[bed::hammers].volume > 0.f && m[bed::engines].volume <= 0.f, "each trade has its own sound");
	auto idle = peace;
	for(auto& w : idle.works)
		w.busy = 0.f;
	auto i = listen(idle, day, here, above(), faith::church);
	check(i[bed::looms].volume <= 0.f && i[bed::saws].volume <= 0.f && i[bed::hammers].volume <= 0.f, "works without workers are silent");

	auto inland = here;
	inland.quay.clear();
	inland.yards.clear();
	auto n = listen(peace, day, inland, above(), faith::church);
	check(n[bed::waves].volume <= 0.f && every(n, cue::gulls) <= 0.f && every(n, cue::ship_bell) <= 0.f, "no harbour inland");

	auto near = listen(peace, day, here, above(-500.f, 300.f, 100.f), faith::church), far = listen(peace, day, here, above(-500.f, 300.f, 3600.f), faith::church);
	check(near[bed::looms].volume > far[bed::looms].volume * 5.f && near[bed::wind].volume < far[bed::wind].volume, "louder close by, windy high up");
	check(m[bed::waves].pan > .1f, "the harbour in the east is to the right when looking north");
	check(listen(peace, day, here, above(0.f, 0.f, 300.f, 3.1416f), faith::church)[bed::waves].pan < -.1f, "and to the left when looking south");

	auto hamlet = peace;
	hamlet.people = 900.f;
	check(listen(hamlet, day, here, above(), faith::church)[bed::market].volume < m[bed::market].volume * .5f, "a village is quieter than a city");
	hamlet.people = 0.f;
	auto z = listen(hamlet, day, layout{}, above(), faith::none);
	for(auto const& v : z.beds)
		check(std::isfinite(v.volume) && std::isfinite(v.pan), "an empty place is fine too");
}

static bool load(sounds& s, sounds::reader const& read) {
	s.unplug();
	for(int i = 0; i < 600 && !s.loaded(); ++i) {
		s.update(happenings{}, look{}, layout{}, above(), 1.f, 0.f, read);
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	return s.loaded();
}

static float loudest(std::vector<float> const& w, size_t from, size_t to) {
	float r = 0.f;
	for(size_t i = from; i < to; ++i)
		r = std::max(r, std::abs(w[i]));
	return r;
}

// Plays a scene for some seconds, sixty pictures a second. "change" may alter it along the way.
template<typename F>
static std::vector<float> play(sounds& s, sounds::reader const& read, float seconds, float volume, happenings h, look l, layout const& here, camera c, F&& change) {
	std::vector<float> wave;
	for(float t = 0.f; t < seconds; t += 1.f / 60.f) {
		change(t, h, l, c);
		s.update(h, l, here, c, volume, 1.f / 60.f, read);
		wave.resize(wave.size() + 1600);
		s.mix(wave.data() + wave.size() - 1600, 800);
	}
	return wave;
}

static void save(std::string const& name, std::vector<float> const& w) {
	std::ofstream f(name, std::ios::binary);
	auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<char const*>(&v), 4); };
	auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<char const*>(&v), 2); };
	uint32_t bytes = uint32_t(w.size() * 2);
	f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4); u16(4); u16(16);
	f.write("data", 4); u32(bytes);
	for(float v : w)
		u16(uint16_t(int16_t(std::clamp(v, -1.f, 1.f) * 32767.f)));
}

int main(int n, char** a) {
	if(n < 3)
		return 2;
	rules();
	auto read = from_folder(a[2]);
	for(auto name : {"market", "birds", "waves", "looms", "engines", "hammers", "saws", "fire", "wind", "bells", "call", "gong", "handbell", "cart_1", "cart_2", "gulls_1", "gulls_2", "ship_bell", "ship_whistle", "train", "cannon", "muskets", "cheer"})
		check(!read(std::string(name) + ".mp3").empty(), "every sound is there");

	happenings peace;
	peace.works = {workshop{trade::mill, 3}, workshop{trade::timber, 1}, workshop{trade::heavy, 2}, workshop{trade::shipyard, 2}};
	peace.rail = 2;
	peace.port = 2;
	peace.steam = .65f;
	look day;
	day.hour = 1;
	auto here = port();
	auto still = [](float, happenings&, look&, camera&) {};

	if(std::string(a[1]) == "write") {
		std::string to = std::string(a[3]) + "/";
		auto scene = [&](char const* name, faith belief, float seconds, happenings h, look l, layout const& where, camera c, auto&& change) {
			sounds s;
			if(!load(s, read))
				return;
			s.arrive(belief);
			save(to + name, play(s, read, seconds, 1.f, h, l, where, c, change));
		};
		scene("1_harbour_town.wav", faith::church, 60.f, peace, day, here, above(450.f, 0.f, 300.f), still);
		scene("2_works.wav", faith::church, 40.f, peace, day, here, above(-560.f, 300.f, 150.f), still);
		scene("3_mosque.wav", faith::mosque, 50.f, happenings{}, day, layout{}, above(0.f, 0.f, 350.f), still);
		scene("4_pagoda.wav", faith::pagoda, 40.f, happenings{}, day, layout{}, above(0.f, 0.f, 350.f), still);
		scene("5_temple.wav", faith::temple, 30.f, happenings{}, day, layout{}, above(0.f, 0.f, 350.f), still);
		auto siege = peace;
		siege.foes = 4;
		siege.siege = .6f;
		scene("6_siege_and_relief.wav", faith::church, 75.f, siege, day, here, above(0.f, 300.f, 400.f), [](float t, happenings& h, look&, camera&) {
			if(t > 40.f) {
				h.foes = 0;
				h.siege = 0.f;
			}
		});
		look winter;
		winter.hour = 3;
		winter.snow = 1.f;
		auto cold = peace;
		cold.month = .5f;
		scene("7_winter_night.wav", faith::church, 30.f, cold, winter, here, above(0.f, 0.f, 500.f), still);
		return 0;
	}

	sounds s;
	check(load(s, read), "the sounds load");
	s.arrive(faith::church);
	auto w = play(s, read, 30.f, 1.f, peace, day, here, above(450.f, 0.f, 300.f), still);
	check(loudest(w, 0, w.size()) > .05f, "something is heard");
	check(loudest(w, 0, w.size()) <= 1.f, "never too loud");
	auto low = play(s, read, 5.f, .01f, peace, day, here, above(450.f, 0.f, 300.f), still);
	check(loudest(low, low.size() / 2, low.size()) <= .0101f, "the volume is obeyed");
	auto none = play(s, read, 3.f, 0.f, peace, day, here, above(450.f, 0.f, 300.f), still);
	check(loudest(none, none.size() / 2, none.size()) == 0.f, "silent at volume 0");
	play(s, read, 2.f, 1.f, peace, day, here, above(450.f, 0.f, 300.f), still);
	std::vector<float> left(48000 * 2 * 3);
	for(size_t i = 0; i < left.size(); i += 1600)
		s.mix(left.data() + i, 800);
	check(loudest(left, left.size() / 2, left.size()) == 0.f, "silent when nobody draws the town");

	sounds empty;
	empty.unplug();
	auto nothing = [](std::string const&) { return std::vector<char>(); };
	check(load(empty, nothing), "missing files do no harm");
	empty.arrive(faith::church);
	auto q = play(empty, nothing, 5.f, 1.f, peace, day, here, above(), still);
	check(loudest(q, 0, q.size()) == 0.f, "and give silence");

	std::printf(wrong ? "%d wrong\n" : "All is well\n", wrong);
	return wrong ? 1 : 0;
}
