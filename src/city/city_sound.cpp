#include "city_sound.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <future>
#include <mutex>
#include <thread>

// On Linux sound_nix.cpp already holds the body of miniaudio
#if defined(_WIN32) || defined(CITY_SOUND_ALONE)
#define MINIAUDIO_IMPLEMENTATION 1
#endif
#define MA_NO_FLAC 1
#define MA_NO_ENCODING 1
#define MA_NO_GENERATION 1
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4701 4702 4703 4706 4127 4244 4245 4267 4310 4324 4456 4457 4459 4505 4389 4388)
#endif
#include "miniaudio.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace city_view {

// --- what should be heard ---

bool troubled(happenings const& h) {
	return h.foes > 0 || h.siege > 0.f || h.taken || h.rebels;
}

mixture listen(happenings const& h, look const& l, layout const& here, camera const& c, city_gen::faith belief) {
	using city_gen::faith;
	mixture m;
	glm::vec2 const at(c.x, c.y), right(std::cos(c.heading), -std::sin(c.heading));
	float const up = c.distance * .45f; // from far away everything is faint, also what is in the middle of the picture

	// "reach" is how far off a sound is half as loud, "size" how big a thing it comes from
	auto from = [&](glm::vec2 place, float reach, float size = 0.f) {
		glm::vec2 d = place - at;
		float away = glm::length(d), off = std::max(0.f, away - size), k = (off * off + up * up) / (reach * reach);
		return loudness{1.f / (1.f + k), std::clamp(glm::dot(d, right) / (away + size + reach * .5f), -.8f, .8f)};
	};
	auto nearest = [&](std::initializer_list<std::vector<spot> const*> lists) {
		std::optional<glm::vec2> best;
		for(auto const* list : lists)
			for(auto const& s : *list)
				if(glm::vec2 p(s.x, s.y); !best || glm::length(p - at) < glm::length(*best - at))
					best = p;
		return best;
	};
	auto set = [](loudness& to, loudness v, float volume) { to = loudness{std::clamp(v.volume * volume, 0.f, 1.f), v.pan}; };
	auto now_and_then = [&](cue q, loudness v, float volume, float every) {
		set(m[q], v, volume);
		m.every[size_t(q)] = every;
	};

	bool const night = l.hour == 3, war = h.foes > 0 || h.siege > 0.f, trouble = troubled(h);
	float const people = std::max(0.f, h.people);
	float const town = std::clamp(std::sqrt(people) * 1.6f, 80.f, 1600.f); // metres from the market to the last houses, more or less

	// the streets
	float streets = (night ? .12f : l.hour == 0 ? .7f : 1.f) * (h.rebels ? .1f : war ? .15f : h.taken ? .4f : 1.f);
	auto crowd = from({0.f, 0.f}, 420.f, town * .6f);
	set(m[bed::market], crowd, .75f * streets * std::clamp(std::sqrt(people / 60000.f), .15f, 1.f));
	if(streets > .05f)
		now_and_then(cue::cart, from({0.f, 0.f}, 380.f, town), .7f * std::min(1.f, streets * 1.5f), std::clamp(500000.f / std::max(people, 1.f), 7.f, 45.f) / std::max(streets, .2f));

	// birds and weather
	bool const summer = h.month > 2.5f && h.month < 9.5f;
	float green = (night ? 0.f : l.hour == 0 ? 1.f : .7f) * (1.f - l.snow) * (summer ? 1.f : 1.f - h.cold * .9f) * (war || h.rebels ? .25f : 1.f);
	set(m[bed::birds], loudness{1.f / (1.f + up * up / (500.f * 500.f)), 0.f}, .5f * green * std::clamp(.45f + glm::length(at) / 2500.f, 0.f, 1.f));
	set(m[bed::wind], loudness{1.f, 0.f}, .12f + .45f * std::clamp((c.distance - 800.f) / 2800.f, 0.f, 1.f) + .25f * l.snow);

	// the harbour
	if(auto shore = nearest({&here.quay, &here.yards, &here.navy, &here.anchorage})) {
		auto v = from(*shore, 420.f);
		set(m[bed::waves], v, .6f);
		if(!night)
			now_and_then(cue::gulls, from(*shore, 700.f), .55f, 18.f);
		if(!h.blockaded && !here.quay.empty()) {
			now_and_then(cue::ship_bell, v, .5f, night ? 90.f : 45.f);
			if(h.steam > .3f || h.steam_warships > 0)
				now_and_then(cue::ship_whistle, from(*shore, 1100.f), .55f, night ? 150.f : 65.f);
		}
	}

	// works, each where life::update puts it
	{
		struct {
			float power = 0.f, lean = 0.f;
		} sum[size_t(bed::count)];
		auto add = [&](bed b, loudness v, float volume) {
			float p = v.volume * volume;
			sum[size_t(b)].power += p * p;
			sum[size_t(b)].lean += p * p * v.pan;
		};
		size_t used = 0, at_yard = 0;
		for(auto const& w : h.works) {
			spot s{};
			if(w.kind == trade::shipyard && at_yard < here.yards.size())
				s = here.yards[at_yard++];
			else if(used < here.works.size())
				s = here.works[used++];
			else
				continue;
			auto v = from({s.x, s.y}, 260.f, 30.f);
			if(w.progress >= 0.f && !night)
				add(bed::hammers, v, .4f); // builders
			if(!w.standing || w.busy <= .05f)
				continue;
			float volume = (.5f + .5f * std::min(1.f, w.busy)) * std::min(1.f, .6f + .1f * float(w.level)) * (night ? .5f : 1.f);
			switch(w.kind) {
			case trade::mill: add(bed::looms, v, volume); break;
			case trade::heavy: add(bed::hammers, v, volume); add(bed::engines, v, volume * .6f); break;
			case trade::shipyard: add(bed::hammers, v, volume); break;
			case trade::timber: add(bed::saws, v, volume); break;
			default: add(bed::engines, v, volume); break;
			}
		}
		for(auto b : {bed::looms, bed::engines, bed::hammers, bed::saws})
			if(auto const& s = sum[size_t(b)]; s.power > 0.f)
				set(m[b], loudness{std::sqrt(s.power), s.lean / s.power}, .7f);
	}
	if(h.rail > 0 && !war && !here.rails.empty() && !here.rails[0].empty())
		now_and_then(cue::train, from(here.rails[0][0], 1100.f), .5f, (night ? 160.f : 80.f) / std::sqrt(float(h.rail)));

	// worship, from the middle of the town
	if(!trouble) {
		auto tower = from({0.f, 0.f}, 1300.f);
		switch(belief) {
		case faith::church: now_and_then(cue::bells, tower, .36f, night ? 300.f : 150.f); break;
		case faith::mosque: now_and_then(cue::call, tower, .36f, 270.f); break;
		case faith::pagoda: now_and_then(cue::gong, tower, .45f, night ? 160.f : 70.f); break;
		case faith::temple: now_and_then(cue::handbell, tower, .5f, night ? 160.f : 45.f); break;
		case faith::none: break;
		}
	}

	// war and unrest
	if(war) {
		auto guns = nearest({&here.foes});
		bool firing = h.siege > 0.f;
		now_and_then(cue::cannon, guns ? from(*guns, 2600.f) : loudness{.7f, 0.f}, firing ? .9f : .5f, firing ? 9.f : 40.f);
		if(firing)
			now_and_then(cue::muskets, guns ? from(*guns, 1100.f) : loudness{.4f, 0.f}, .6f, 24.f);
	} else if(h.blockaded && !here.blockade.empty())
		now_and_then(cue::cannon, from({here.blockade[0].x, here.blockade[0].y}, 2600.f), .5f, 50.f);
	if(h.rebels)
		now_and_then(cue::muskets, from({0.f, 0.f}, 900.f, town * .5f), .7f, 14.f);
	// as many fires as life::update lights
	int32_t burning = h.siege > 0.f ? 2 + int32_t(h.siege * 10.f) : 0;
	burning = std::max({burning, h.taken ? 4 : 0, h.rebels ? 7 : 0, h.anger > 5.f ? int32_t(h.anger) - 4 : 0});
	float heat = 0.f, lean = 0.f;
	for(int32_t i = 0; i < std::min(burning, int32_t(here.fires.size())); ++i) {
		auto v = from({here.fires[size_t(i)].x, here.fires[size_t(i)].y}, 200.f);
		heat += v.volume * v.volume;
		lean += v.volume * v.volume * v.pan;
	}
	if(heat > 0.f)
		set(m[bed::fire], loudness{std::sqrt(heat), lean / heat}, .7f);

	set(m[cue::cheer], crowd, .9f); // "sounds" knows when
	return m;
}

// --- playing it ---

namespace {

constexpr float rate = 48000.f;

struct recording {
	std::vector<int16_t> wave; // one channel
	float pace = 1.f;        // how far to move for each of ours
};
struct part { // where a recording goes
	char const* file;
	bool goes_on;
	size_t slot;
};
constexpr part parts[] = {
	{"market.mp3", true, size_t(bed::market)}, {"birds.mp3", true, size_t(bed::birds)}, {"waves.mp3", true, size_t(bed::waves)},
	{"looms.mp3", true, size_t(bed::looms)}, {"engines.mp3", true, size_t(bed::engines)}, {"hammers.mp3", true, size_t(bed::hammers)},
	{"saws.mp3", true, size_t(bed::saws)}, {"fire.mp3", true, size_t(bed::fire)}, {"wind.mp3", true, size_t(bed::wind)},
	{"bells.mp3", false, size_t(cue::bells)}, {"call.mp3", false, size_t(cue::call)}, {"gong.mp3", false, size_t(cue::gong)},
	{"handbell.mp3", false, size_t(cue::handbell)}, {"cart_1.mp3", false, size_t(cue::cart)}, {"cart_2.mp3", false, size_t(cue::cart)},
	{"gulls_1.mp3", false, size_t(cue::gulls)}, {"gulls_2.mp3", false, size_t(cue::gulls)}, {"ship_bell.mp3", false, size_t(cue::ship_bell)},
	{"ship_whistle.mp3", false, size_t(cue::ship_whistle)}, {"train.mp3", false, size_t(cue::train)}, {"cannon.mp3", false, size_t(cue::cannon)},
	{"muskets.mp3", false, size_t(cue::muskets)}, {"cheer.mp3", false, size_t(cue::cheer)},
};

struct library {
	recording beds[size_t(bed::count)];
	std::vector<recording> cues[size_t(cue::count)];
};

recording decode(std::vector<char> const& file, bool goes_on) {
	recording r;
	ma_decoder d;
	auto wanted = ma_decoder_config_init(ma_format_s16, 1, 0);
	if(file.empty() || ma_decoder_init_memory(file.data(), file.size(), &wanted, &d) != MA_SUCCESS)
		return r;
	r.pace = float(d.outputSampleRate) / rate;
	int16_t some[4096];
	ma_uint64 got = 0;
	while(r.wave.size() < 48000u * 180u && ma_decoder_read_pcm_frames(&d, some, 4096, &got) == MA_SUCCESS && got > 0)
		r.wave.insert(r.wave.end(), some, some + got);
	ma_decoder_uninit(&d);
	size_t edge = size_t(d.outputSampleRate) / 10; // mp3 adds a little silence at both ends
	size_t seam = size_t(d.outputSampleRate);
	if(goes_on) { // let the end run over into the beginning, so that it can go round
		if(r.wave.size() < 2 * edge + 3 * seam)
			return recording{};
		std::vector<int16_t> round(r.wave.begin() + ptrdiff_t(edge), r.wave.end() - ptrdiff_t(edge));
		size_t n = round.size() - seam;
		for(size_t i = 0; i < seam; ++i) {
			float t = float(i) / float(seam) * 1.5708f;
			round[i] = int16_t(std::clamp(float(round[i]) * std::sin(t) + float(round[n + i]) * std::cos(t), -32767.f, 32767.f));
		}
		round.resize(n);
		r.wave = std::move(round);
	}
	if(r.wave.size() < 16)
		return recording{};
	return r;
}

// Steps lightly from one volume to another, so that nothing clicks
struct fader {
	float left = 0.f, right = 0.f;
	void towards(float l, float r, float k) {
		left += (l - left) * k;
		right += (r - right) * k;
	}
};
glm::vec2 split(loudness v) { // the same strength wherever it comes from
	float a = (std::clamp(v.pan, -1.f, 1.f) + 1.f) * .7854f;
	return glm::vec2(std::cos(a), std::sin(a)) * v.volume * 1.4142f;
}
float sample(recording const& r, double at, bool goes_on) {
	size_t i = size_t(at), n = r.wave.size(), j = i + 1;
	if(j >= n)
		j = goes_on ? 0 : n - 1;
	float f = float(at - double(i));
	float a = float(r.wave[i]), b = float(r.wave[j]);
	return (a + (b - a) * f) / 32768.f;
}

} // namespace

struct sounds::works {
	struct turn { // one recording being played once
		recording const* what;
		cue kind;
		double at = 0.;
		float speed = 1.f, lean = 0.f;
		fader f = {};
	};

	std::mutex lock; // for what the sound card's thread reads: everything down to the line
	library all;
	bool ready = false;
	mixture goal;
	float master_goal = 0.f, master = 0.f;
	double bed_at[size_t(bed::count)] = {};
	fader bed_f[size_t(bed::count)];
	std::vector<turn> turns;
	float unattended = 0.f; // seconds since the last update
	// ---

	std::future<std::unique_ptr<library>> coming;
	bool asked = false, tried = false, plugged = true, running = false;
	ma_device device;
	bool has_device = false;
	city_gen::faith belief = city_gen::faith::none;
	float wait[size_t(cue::count)] = {}; // in shares of the time between two
	bool was_troubled = false, arrived = false;
	uint32_t dice = 2463534242u;

	float roll() { // 0 to 1
		dice ^= dice << 13;
		dice ^= dice >> 17;
		dice ^= dice << 5;
		return float(dice & 0xffffffu) / float(0x1000000u);
	}

	void mix(float* out, size_t frames) {
		std::lock_guard hold(lock);
		std::fill(out, out + frames * 2, 0.f);
		if(!ready)
			return;
		unattended += float(frames) / rate;
		float want = unattended > .5f ? 0.f : master_goal; // nobody is drawing the town any more
		if(want <= 0.f && master < .0001f) {
			master = 0.f;
			return;
		}
		constexpr float slow = 1.f / (rate * .25f), quick = 1.f / (rate * .03f);
		for(size_t b = 0; b < size_t(bed::count); ++b) {
			auto const& r = all.beds[b];
			auto& f = bed_f[b];
			auto g = split(goal.beds[b]);
			if(r.wave.empty() || (goal.beds[b].volume <= 0.f && f.left + f.right < .0001f))
				continue;
			for(size_t i = 0; i < frames; ++i) {
				f.towards(g.x, g.y, slow);
				float s = sample(r, bed_at[b], true);
				out[i * 2] += s * f.left;
				out[i * 2 + 1] += s * f.right;
				bed_at[b] += double(r.pace);
				while(bed_at[b] >= double(r.wave.size()))
					bed_at[b] -= double(r.wave.size());
			}
		}
		for(auto& t : turns) {
			auto v = goal.cues[size_t(t.kind)];
			if(t.kind != cue::cheer && goal.every[size_t(t.kind)] <= 0.f)
				v.volume = 0.f; // the siege began in the middle of the bells
			v.pan = std::clamp(v.pan + t.lean, -1.f, 1.f);
			auto g = split(v);
			if(t.at <= 0.)
				t.f = fader{g.x, g.y};
			double step = double(t.what->pace * t.speed), end = double(t.what->wave.size());
			for(size_t i = 0; i < frames && t.at < end; ++i) {
				t.f.towards(g.x, g.y, slow);
				float s = sample(*t.what, t.at, false);
				out[i * 2] += s * t.f.left;
				out[i * 2 + 1] += s * t.f.right;
				t.at += step;
			}
		}
		std::erase_if(turns, [](turn const& t) { return t.at >= double(t.what->wave.size()); });
		for(size_t i = 0; i < frames; ++i) {
			master += (want - master) * quick;
			for(size_t k = 0; k < 2; ++k) { // straight up to .7, then bending so that it never goes over 1
				float s = out[i * 2 + k], a = std::abs(s);
				if(a > .7f)
					s = std::copysign(.7f + .3f * std::tanh((a - .7f) / .3f), s);
				out[i * 2 + k] = s * master;
			}
		}
	}

	void plug() {
		if(!plugged || running)
			return;
		if(!tried) {
			tried = true;
			auto c = ma_device_config_init(ma_device_type_playback);
			c.playback.format = ma_format_f32;
			c.playback.channels = 2;
			c.sampleRate = ma_uint32(rate);
			c.dataCallback = [](ma_device* d, void* out, void const*, ma_uint32 frames) { static_cast<works*>(d->pUserData)->mix(static_cast<float*>(out), frames); };
			c.pUserData = this;
			has_device = ma_device_init(nullptr, &c, &device) == MA_SUCCESS;
		}
		running = has_device && ma_device_start(&device) == MA_SUCCESS;
		if(!running)
			plugged = false; // no sound card: don't ask again
	}

	void fetch(reader const& read) {
		if(!asked) { // the files are read here and now, but worked out on the side: that takes a while
			asked = true;
			std::vector<std::vector<char>> files;
			for(auto const& p : parts)
				files.push_back(read(p.file));
			coming = std::async(std::launch::async, [files = std::move(files)]() {
				auto l = std::make_unique<library>();
				for(size_t i = 0; i < std::size(parts); ++i) {
					auto r = decode(files[i], parts[i].goes_on);
					if(r.wave.empty())
						continue;
					if(parts[i].goes_on)
						l->beds[parts[i].slot] = std::move(r);
					else
						l->cues[parts[i].slot].push_back(std::move(r));
				}
				return l;
			});
		}
		if(coming.valid() && coming.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			auto l = coming.get();
			std::lock_guard hold(lock);
			all = std::move(*l);
			ready = true;
		}
	}

	bool playing(cue q) const {
		return std::any_of(turns.begin(), turns.end(), [&](turn const& t) { return t.kind == q; });
	}
	void play(cue q) { // with the lock held
		auto const& list = all.cues[size_t(q)];
		if(list.empty() || turns.size() >= 12)
			return;
		turn t{&list[std::min(list.size() - 1, size_t(roll() * float(list.size())))], q};
		if(q == cue::cart || q == cue::gulls || q == cue::cannon || q == cue::muskets) { // never quite the same twice
			t.speed = .92f + roll() * .16f;
			t.lean = (roll() - .5f) * .9f;
		}
		turns.push_back(t);
	}
};

sounds::sounds() : w(std::make_unique<works>()) { }
sounds::~sounds() {
	if(w->has_device)
		ma_device_uninit(&w->device);
}

void sounds::arrive(city_gen::faith belief) {
	std::lock_guard hold(w->lock);
	w->belief = belief;
	w->arrived = false;
	w->turns.clear();
	for(auto& q : w->wait)
		q = .1f + w->roll() * .7f;
	for(auto q : {cue::bells, cue::call, cue::gong, cue::handbell, cue::cannon}) // what tells most about the place comes soon
		w->wait[size_t(q)] = .04f + w->roll() * .03f;
}

void sounds::leave() {
	{
		std::lock_guard hold(w->lock);
		w->master_goal = 0.f;
	}
	if(!w->running)
		return;
	for(int32_t i = 0; i < 20; ++i) { // a tenth of a second at most, to fade out
		{
			std::lock_guard hold(w->lock);
			if(w->master < .01f)
				break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	ma_device_stop(&w->device);
	w->running = false;
}

void sounds::update(happenings const& h, look const& l, layout const& here, camera const& c, float volume, float dt, reader const& read) {
	if(volume <= 0.f && !w->running)
		return; // nothing is loaded for somebody who has turned the sound off
	w->fetch(read);
	w->plug();
	auto m = listen(h, l, here, c, w->belief);
	bool trouble = troubled(h);

	std::lock_guard hold(w->lock);
	w->unattended = 0.f;
	w->master_goal = std::clamp(volume, 0.f, 1.f);
	w->goal = m;
	if(!w->ready)
		return;
	if(volume > 0.f) {
		for(size_t q = 0; q < size_t(cue::count); ++q) {
			if(m.every[q] <= 0.f || (w->wait[q] -= dt / m.every[q]) > 0.f)
				continue;
			if(w->playing(cue(q)) && m.every[q] > 30.f) {
				w->wait[q] = .1f;
				continue;
			}
			w->play(cue(q));
			w->wait[q] = .6f + w->roll() * .8f;
		}
	}
	if(w->arrived && w->was_troubled && !trouble) { // the enemy is gone: joy, and the bells
		w->play(cue::cheer);
		for(auto q : {cue::bells, cue::call, cue::gong, cue::handbell})
			w->wait[size_t(q)] = .03f;
	}
	w->was_troubled = trouble;
	w->arrived = true;
}

void sounds::unplug() {
	w->plugged = false;
}
bool sounds::loaded() {
	std::lock_guard hold(w->lock);
	return w->ready;
}
void sounds::mix(float* out, size_t frames) {
	w->mix(out, frames);
}

} // namespace city_view
