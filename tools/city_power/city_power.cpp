// Draws the seat of government in a real city under each kind of rule, without the game.
//   city_power <out folder> <folder> <province> <flags folder> <square, front, town, late or night>
//   city_power <out folder> made <seed> <style 0-6> <flags folder> <palace, town or other>
// The second way draws the palace of an invented capital. One view each time, because the light moves slowly from one hour to the next. Run several side by side.
// The city's pictures must lie in the folder as <province>_land.rgba and so on: raw RGBA, with the size in <province>_land.size.
// A flag is <name>.rgba with <name>.size. Without any, the country's colour is used.
// Build: see .github/workflows/city-power.yml
#include "city_gen.hpp"
#include "city_life.hpp"
#include <GLFW/glfw3.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace city_view;

namespace {
std::vector<char> bytes(std::string const& name) {
	std::ifstream f(name, std::ios::binary);
	return {std::istreambuf_iterator<char>(f), {}};
}
struct shot {
	char const* name;
	power who;
	char const* flag;
};
struct view {
	char const* name;
	float x, y, distance, heading, pitch; // metres from the seat, outwards and across
	float people;
	int32_t hour;
};
} // namespace

int main(int argc, char** argv) {
	if(argc != 6 && argc != 7)
		return 2;
	bool made = argc == 7;
	std::string const wanted = argv[argc - 1], flags = argv[argc - 2];
	int32_t const w = 1600, h = 900;
	if(!glfwInit())
		return 1;
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_DEPTH_BITS, 24);
	auto* window = glfwCreateWindow(w, h, "city", nullptr, nullptr);
	if(!window)
		return 1;
	glfwMakeContextCurrent(window);
	glewExperimental = GL_TRUE;
	if(glewInit() != GLEW_OK)
		return 1;

	std::string base = std::string(argv[2]) + "/" + argv[3], wrong;
	layout places;
	auto text = made ? std::vector<char>{} : bytes(base + "_places.txt");
	if(!made && (!read_places(std::string_view(text.data(), text.size()), places, wrong) || !places.rulers.stands())) {
		std::printf("no seat: %s\n", wrong.c_str());
		return 1;
	}
	std::vector<char> raw[5];
	picture p[5];
	char const* kinds[] = {"_land", "_town", "_mask", "_far", "_zones"};
	for(int32_t i = 0; i < 5 && !made; ++i) {
		raw[i] = bytes(base + kinds[i] + ".rgba");
		std::ifstream(base + kinds[i] + ".size") >> p[i].w >> p[i].h;
		p[i].rgba = reinterpret_cast<uint8_t const*>(raw[i].data());
		if(raw[i].empty() || raw[i].size() != size_t(p[i].w) * size_t(p[i].h) * 4)
			return 1;
	}
	renderer gl;
	city_gen::town invented;
	uint8_t const nothing[4] = {0, 0, 0, 0};
	if(made) {
		city_gen::site s;
		s.seed = uint32_t(std::atoi(argv[3]));
		s.houses = city_gen::style(std::atoi(argv[4]));
		s.soil = s.houses == city_gen::style::arab ? city_gen::ground::desert : s.houses == city_gen::style::african || s.houses == city_gen::style::indian ? city_gen::ground::dry : city_gen::ground::fields;
		s.belief = std::array{city_gen::faith::church, city_gen::faith::church, city_gen::faith::mosque, city_gen::faith::pagoda, city_gen::faith::temple, city_gen::faith::mosque, city_gen::faith::church}[size_t(s.houses)];
		s.coast = s.seed % 2 == 0;
		s.sea = 1.f;
		s.ruled_from = true;
		invented = city_gen::make(s);
		if(invented.places.palace.empty()) {
			std::puts("no room for a palace");
			return 1;
		}
		auto const& q = invented.places.palace[0];
		places.rulers = town_palace(q.x, q.y, q.turn, manner(s.houses));
		for(auto const& b : invented.places.bastions)
			places.bastions.push_back({b.x, b.y, b.turn});
		places.ramparts = invented.places.ramparts;
		places.wall_top = invented.places.wall_top;
		places.mills = false;
		places.sprawling = true;
		auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
		p[0] = pic(invented.land);
		p[1] = pic(invented.built);
		p[2] = pic(invented.mask);
		p[3] = pic(invented.far_land);
		p[4] = picture{nothing, 1, 1};
	}
	auto file = made ? invented.file : bytes(base + ".city");
	if(!gl.load(file.data(), file.size(), p[0], p[1], p[2], p[3], p[4], places.changes)) {
		std::puts(gl.error().c_str());
		return 1;
	}
	life doings;
	doings.move_to(places);

	GLuint frame = 0, paint[2] = {0, 0};
	glGenFramebuffers(1, &frame);
	glGenRenderbuffers(2, paint);
	glBindRenderbuffer(GL_RENDERBUFFER, paint[0]);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
	glBindRenderbuffer(GL_RENDERBUFFER, paint[1]);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
	glBindFramebuffer(GL_FRAMEBUFFER, frame);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, paint[0]);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, paint[1]);

	uint32_t const ours = 0xb02a35;
	shot const shots[] = {
		{"1_crown", {rule::crown, false, false, ours, {}}, "crown"},
		{"2_republic", {rule::republic, true, false, ours, {}}, "republic"},
		{"3_fascist", {rule::fascist, false, false, ours, {}}, "fascist"},
		{"4_communist", {rule::communist, false, false, ours, {}}, "communist"},
		{"5_crown_elected", {rule::crown, true, false, ours, {}}, "crown"},
		{"6_dictator", {rule::republic, false, false, ours, {}}, "republic"},
		{"7_elsewhere", {rule::elsewhere, true, false, ours, {}}, "republic"},
		{"8_lost", {rule::crown, false, true, 0x4b5a78, {}}, ""},
	};
	view const views[] = {
		{"square", 4.f, -2.f, 300.f, -2.188f + .62f, .36f, 120000.f, 0},
		{"front", 20.f, -2.f, 150.f, -2.188f + .35f, .22f, 120000.f, 0},
		{"town", -60.f, 0.f, 900.f, .95f, .36f, 120000.f, 0},
		{"late", 0.f, 0.f, 420.f, -2.188f - .5f, .45f, 650000.f, 1},
		{"night", 4.f, -2.f, 300.f, -2.188f + .62f, .36f, 120000.f, 3},
	};
	float const ahead = -1.5708f - places.rulers.turn;
	view const made_views[] = {
		{"palace", 2.f, 0.f, 185.f, ahead + .5f, .36f, 60000.f, 0},
		{"town", 0.f, 0.f, 620.f, ahead + .5f, .5f, 60000.f, 0},
		{"other", 2.f, 0.f, 185.f, ahead - .6f, .36f, 60000.f, 0},
	};
	bool bad = false;
	for(auto const& s : shots)
		for(auto const& v : made ? std::vector<view>(std::begin(made_views), std::end(made_views)) : std::vector<view>(std::begin(views), std::end(views))) {
			if(wanted != v.name)
				continue;
			if(made ? (wanted == "palace" ? s.name[0] > '4' : wanted == "town" ? s.name[0] != '1' : s.name[0] != '7') : s.name[0] > '4' && wanted != "square")
				continue;
			happenings now;
			now.people = v.people;
			now.fort = v.people < 300000.f ? 1 : 0;
			now.colour = s.who.colour;
			now.government = s.who;
			if(auto f = bytes(flags + "/" + s.flag + ".rgba"); !f.empty()) {
				int32_t fw = 0, fh = 0;
				std::ifstream(flags + "/" + s.flag + ".size") >> fw >> fh;
				if(f.size() == size_t(fw) * size_t(fh) * 4)
					now.government.flag = shrink_flag(reinterpret_cast<uint8_t const*>(f.data()), fw, fh);
			}
			look town;
			town.year = made ? city_gen::year_of(now.people) : year_of(places.growth, now.people);
			town.walls = now.fort > 0 ? 1.f : 0.f;
			town.hour = v.hour;
			town.time = 20.f;
			doings.settle(town, now);
			doings.update(gl, town, now, .01f);
			camera c;
			float k = std::cos(places.rulers.turn), m = std::sin(places.rulers.turn);
			c.x = places.rulers.x + v.x * k - v.y * m;
			c.y = places.rulers.y + v.x * m + v.y * k;
			c.distance = v.distance;
			c.heading = v.heading;
			c.pitch = v.pitch;
			gl.draw(w, h, c, town, frame);
			std::vector<uint8_t> out(size_t(w) * size_t(h) * 3);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, out.data());
			bool trouble = glGetError() != GL_NO_ERROR;
			bad |= trouble;
			auto name = std::string(argv[1]) + "/" + (made ? std::string("made") + argv[4] + "_" : std::string()) + v.name + "_" + s.name + ".ppm";
			std::ofstream f(name, std::ios::binary);
			f << "P6 " << w << ' ' << h << " 255\n";
			for(int32_t y = h - 1; y >= 0; --y)
				f.write(reinterpret_cast<char const*>(out.data()) + size_t(y) * size_t(w) * 3, w * 3);
			std::printf("%s: %s\n", name.c_str(), trouble ? "the graphics card complained" : "ok");
			std::fflush(stdout);
		}
	return bad ? 1 : 0;
}
