// Draws towns to pictures without the game, and counts the triangles each picture took.
//   city_shots <folder for pictures> made <seed> <style 0-6> <coast 0/1> <townspeople> <shots file>
//   city_shots <folder for pictures> real <folder> <province> <townspeople> <shots file>
// Each line of the shots file: name x y distance heading pitch hour (0-3) snow fine (0/1)
// A real city's pictures must lie in the folder as <province>_land.rgba and so on: raw RGBA, with the size in <province>_land.size.
// With -DBEFORE it builds against the renderer as it was before city_light, to compare.
#include "city_gen.hpp"
#include "city_life.hpp"
#include <GLFW/glfw3.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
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
struct canvas { // like the game's: several samples per pixel, then put together
	GLuint many = 0, whole = 0, paint[3] = {0, 0, 0};
	canvas(int32_t w, int32_t h) {
		glGenFramebuffers(1, &many);
		glGenFramebuffers(1, &whole);
		glGenRenderbuffers(3, paint);
		glBindRenderbuffer(GL_RENDERBUFFER, paint[0]);
		glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);
		glBindRenderbuffer(GL_RENDERBUFFER, paint[1]);
		glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH24_STENCIL8, w, h);
		glBindRenderbuffer(GL_RENDERBUFFER, paint[2]);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
		glBindFramebuffer(GL_FRAMEBUFFER, many);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, paint[0]);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, paint[1]);
		glBindFramebuffer(GL_FRAMEBUFFER, whole);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, paint[2]);
	}
	~canvas() {
		glDeleteFramebuffers(1, &many);
		glDeleteFramebuffers(1, &whole);
		glDeleteRenderbuffers(3, paint);
	}
};
} // namespace

int main(int argc, char** argv) {
	if(argc != 7 && argc != 8) {
		std::puts("see the top of city_shots.cpp");
		return 2;
	}
	bool real = std::string(argv[2]) == "real";
	if(!glfwInit())
		return 1;
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	auto* window = glfwCreateWindow(64, 64, "city", nullptr, nullptr);
	if(!window)
		return 1;
	glfwMakeContextCurrent(window);
	glewExperimental = GL_TRUE;
	if(glewInit() != GLEW_OK)
		return 1;
	while(glGetError()) { }

	renderer gl;
	life doings;
	look town;
	happenings now;
	layout places;
	std::function<bool()> load;
	uint8_t const nothing[4] = {0, 0, 0, 0};
	now.people = float(std::atof(argv[argc - 2]));
	if(real) {
		std::string base = std::string(argv[3]) + "/" + argv[4], wrong;
		auto text = bytes(base + "_places.txt");
		if(!read_places(std::string_view(text.data(), text.size()), places, wrong)) {
			std::puts(wrong.c_str());
			return 1;
		}
		static std::array<std::vector<char>, 5> raw;
		std::array<picture, 5> p;
		char const* kinds[] = {"_land", "_town", "_mask", "_far", "_zones"};
		for(int32_t i = 0; i < 5; ++i) {
			raw[i] = bytes(base + kinds[i] + ".rgba");
			std::ifstream(base + kinds[i] + ".size") >> p[i].w >> p[i].h;
			p[i].rgba = reinterpret_cast<uint8_t const*>(raw[i].data());
			if(raw[i].empty() || raw[i].size() != size_t(p[i].w) * size_t(p[i].h) * 4)
				return 1;
		}
		auto file = bytes(base + ".city");
		load = [&gl, file, p] { return gl.load(file.data(), file.size(), p[0], p[1], p[2], p[3], p[4], {}); };
		town.year = year_of(places.growth, now.people);
	} else {
		city_gen::site s;
		s.seed = uint32_t(std::atoi(argv[3]));
		s.houses = city_gen::style(std::atoi(argv[4]));
		s.coast = std::atoi(argv[5]) != 0;
		s.sea = 1.f;
		auto t = city_gen::make(s);
		load = [&gl, &nothing, t] {
			auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
			return gl.load(t.file.data(), t.file.size(), pic(t.land), pic(t.built), pic(t.mask), pic(t.far_land), picture{nothing, 1, 1}, {});
		};
		places.fires = spots(t.places.fires);
		places.bastions = spots(t.places.bastions);
		places.ramparts = t.places.ramparts;
		places.wall_top = t.places.wall_top;
		places.mills = false;
		town.year = city_gen::year_of(now.people);
	}
	now.fort = 1;
	auto begin = [&] { // the sky of another hour comes slowly, except in a town just loaded
		if(!load()) {
			std::puts(gl.error().c_str());
			return false;
		}
		doings = life{};
		doings.move_to(places);
		doings.settle(town, now);
		town.time = 20.f;
		doings.update(gl, town, now, .01f);
		gl.smoke.push_back(puff{places.fires.empty() ? 0.f : places.fires[0].x, places.fires.empty() ? 0.f : places.fires[0].y, 6.f, 14.f, 2.f, .3f, 1.f}); // one fire, for the glow
		return true;
	};

	GLuint query = 0;
	glGenQueries(1, &query);
	std::ifstream list(argv[argc - 1]);
	std::string name;
	camera c;
	float fine = 1.f, snow = 0.f;
	int32_t shots = 0, bad = 0, hour = -1;
	while(list >> name >> c.x >> c.y >> c.distance >> c.heading >> c.pitch >> town.hour >> snow >> fine) {
		if(hour != town.hour && !begin())
			return 1;
		hour = town.hour;
		town.snow = snow;
		int32_t const w = ++shots % 2 ? 1600 : 1440, h = w * 9 / 16; // another size each time, as when the window changes
		canvas target(w, h);
#ifndef BEFORE
		town.fine = fine > .5f;
#endif
		glBeginQuery(GL_PRIMITIVES_GENERATED, query);
		gl.draw(w, h, c, town, target.many);
		glEndQuery(GL_PRIMITIVES_GENERATED);
		GLuint triangles = 0;
		glGetQueryObjectuiv(query, GL_QUERY_RESULT, &triangles);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, target.many);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.whole);
		glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, target.whole);
		std::vector<uint8_t> out(size_t(w) * size_t(h) * 3);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, out.data());
		auto wrong = glGetError();
		bad += wrong != 0;
		std::ofstream f(std::string(argv[1]) + "/" + name + ".ppm", std::ios::binary);
		f << "P6 " << w << ' ' << h << " 255\n";
		for(int32_t y = h - 1; y >= 0; --y)
			f.write(reinterpret_cast<char const*>(out.data()) + size_t(y) * size_t(w) * 3, w * 3);
		std::printf("%s: %u thousand triangles%s\n", name.c_str(), triangles / 1000, wrong ? ", the graphics card complained" : "");
	}
#ifndef BEFORE
	if(!gl.trouble().empty()) {
		std::puts(gl.trouble().c_str());
		return 1;
	}
#endif
	return shots == 0 || bad ? 1 : 0;
}
