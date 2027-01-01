// Draws a town to a picture without the game, to see what a change does.
//   city_look <out.ppm> made <seed> <style 0-6> <coast 0/1> <townspeople> <years since conquest, -1 for none> <distance> <hour 0-3>
//   city_look <out.ppm> real <folder> <province> <townspeople> <years since conquest> <distance> <hour 0-3>
// Add the word winter at the end for snow.
// A real city's pictures must lie in the folder as <province>_land.rgba and so on: raw RGBA, with the size in <province>_land.size.
// Build: c++ -std=c++20 -O2 -I src/city tools/city_look/city_look.cpp src/city/city_*.cpp (not city_scene.cpp) -lglfw -lGLEW -lGL
#include "city_gen.hpp"
#include "city_life.hpp"
#include <GLFW/glfw3.h>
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
std::vector<spot> spots(std::vector<city_gen::place> const& l) {
	std::vector<spot> r;
	for(auto const& q : l)
		r.push_back({q.x, q.y, q.turn});
	return r;
}
} // namespace

int main(int argc, char** argv) {
	bool winter = argc > 1 && std::string(argv[argc - 1]) == "winter";
	argc -= winter;
	if(argc != 10 && argc != 9) {
		std::puts("see the top of city_look.cpp");
		return 2;
	}
	bool real = std::string(argv[2]) == "real";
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

	renderer gl;
	life doings;
	look town;
	happenings now;
	layout places;
	float years = 0.f, distance = 0.f;
	uint8_t const nothing[4] = {0, 0, 0, 0};
	bool loaded = false;
	if(real) {
		std::string base = std::string(argv[3]) + "/" + argv[4], wrong;
		auto text = bytes(base + "_places.txt");
		if(!read_places(std::string_view(text.data(), text.size()), places, wrong)) {
			std::puts(wrong.c_str());
			return 1;
		}
		std::vector<char> raw[5];
		picture p[5];
		char const* kinds[] = {"_land", "_town", "_mask", "_far", "_zones"};
		for(int32_t i = 0; i < 5; ++i) {
			raw[i] = bytes(base + kinds[i] + ".rgba");
			std::ifstream(base + kinds[i] + ".size") >> p[i].w >> p[i].h;
			p[i].rgba = reinterpret_cast<uint8_t const*>(raw[i].data());
			if(raw[i].empty() || raw[i].size() != size_t(p[i].w) * size_t(p[i].h) * 4)
				return 1;
		}
		auto file = bytes(base + ".city");
		loaded = gl.load(file.data(), file.size(), p[0], p[1], p[2], p[3], p[4], {});
		now.people = float(std::atof(argv[5]));
		years = float(std::atof(argv[6]));
		distance = float(std::atof(argv[7]));
		town.year = year_of(places.growth, now.people);
	} else {
		city_gen::site s;
		s.seed = uint32_t(std::atoi(argv[3]));
		s.houses = city_gen::style(std::atoi(argv[4]));
		s.coast = std::atoi(argv[5]) != 0;
		s.sea = 1.f;
		auto t = city_gen::make(s);
		auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
		loaded = gl.load(t.file.data(), t.file.size(), pic(t.land), pic(t.built), pic(t.mask), pic(t.far_land), picture{nothing, 1, 1}, {});
		places.fires = spots(t.places.fires);
		places.posts = spots(t.places.posts);
		places.bastions = spots(t.places.bastions);
		places.ramparts = t.places.ramparts;
		places.wall_top = t.places.wall_top;
		places.mills = false;
		places.sprawling = true;
		now.people = float(std::atof(argv[6]));
		years = float(std::atof(argv[7]));
		distance = float(std::atof(argv[8]));
		town.year = city_gen::year_of(now.people);
	}
	if(!loaded) {
		std::puts(gl.error().c_str());
		return 1;
	}
	now.fort = 1;
	now.colour = 0x2f55a4;
	if(winter)
		now.month = 0.5f;
	if(years >= 0.f) {
		now.past.conquest = now.past.handover = years;
		now.past.grip = std::max(0.f, 1.f - years / 20.f);
		now.past.foreign = years < 20.f;
	}
	town.hour = std::atoi(argv[argc - 1]);
	doings.move_to(places);
	doings.settle(town, now);
	town.time = 20.f;
	doings.update(gl, town, now, .01f);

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
	camera c;
	c.x = c.y = 0.f;
	if(distance < 200.f && !places.posts.empty()) { // close enough to look at a guard post
		c.x = places.posts[0].x;
		c.y = places.posts[0].y;
	} else if(distance < 700.f && !places.fires.empty()) { // or at the first ruin
		c.x = places.fires[0].x;
		c.y = places.fires[0].y;
	}
	c.distance = distance;
	c.pitch = .55f;
	gl.draw(w, h, c, town, frame);
	std::vector<uint8_t> out(size_t(w) * size_t(h) * 3);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, out.data());
	auto wrong = glGetError();
	std::ofstream f(argv[1], std::ios::binary);
	f << "P6 " << w << ' ' << h << " 255\n";
	for(int32_t y = h - 1; y >= 0; --y)
		f.write(reinterpret_cast<char const*>(out.data()) + size_t(y) * size_t(w) * 3, w * 3);
	std::printf("%s: %s\n", argv[1], wrong ? "the graphics card complained" : "ok");
	return wrong ? 1 : 0;
}
