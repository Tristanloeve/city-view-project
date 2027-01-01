// Draws invented towns to pictures without the game, to see whether they differ and sit right on their hills.
//   city_shapes <list> <folder for pictures> [every n-th line] [starting at]
// Each line of the list, # starts a remark:
//   name seed style soil faith coast river sea(degrees) land cape | townspeople fort rail works camps | x y distance heading pitch hour snow
// x and y may be a word instead: "castle", "works", "station", "camp", "quay", "rim", followed by a number in the list.
// Build: c++ -std=c++20 -O2 -I src/city tools/city_shapes/city_shapes.cpp src/city/city_{gen,gl,life}.cpp -pthread -lglfw -lGLEW -lGL
#include "city_gen.hpp"
#include "city_life.hpp"
#include <GLFW/glfw3.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

using namespace city_view;

namespace {
std::vector<spot> spots(std::vector<city_gen::place> const& l) {
	std::vector<spot> r;
	for(auto const& q : l)
		r.push_back({q.x, q.y, q.turn, q.distant});
	return r;
}
std::vector<glm::vec2> line(std::vector<city_gen::place> const& l) {
	std::vector<glm::vec2> r;
	for(auto const& q : l)
		r.emplace_back(q.x, q.y);
	return r;
}
layout layout_of(city_gen::town const& t) { // as in city_scene.cpp
	auto const& p = t.places;
	layout l;
	l.works = spots(p.works);
	l.yards = spots(p.yards);
	l.quay = spots(p.quay);
	for(auto const& q : l.quay)
		l.cranes.push_back(spot{q.x - std::sin(q.turn) * 14.f, q.y + std::cos(q.turn) * 14.f, q.turn - 1.5708f});
	l.navy = spots(p.navy);
	l.anchorage = spots(p.anchorage);
	l.blockade = spots(p.blockade);
	l.bastions = spots(p.bastions);
	l.outworks = spots(p.outworks);
	l.fires = spots(p.fires);
	l.posts = spots(p.posts);
	l.friends = spots(p.friends);
	l.foes = spots(p.foes);
	for(auto const& r : p.rails)
		l.rails.push_back(line(r));
	l.lane = line(p.lane);
	l.hills = t.hills;
	l.wall_top = p.wall_top;
	l.ramparts = p.ramparts;
	l.mills = false;
	l.sprawling = true;
	return l;
}
} // namespace

int main(int argc, char** argv) {
	if(argc < 3) {
		std::puts("see the top of city_shapes.cpp");
		return 2;
	}
	int32_t const w = 1280, h = 720;
	int32_t every = argc > 3 ? std::atoi(argv[3]) : 1, from = argc > 4 ? std::atoi(argv[4]) : 0;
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
	GLuint many = 0, whole = 0, paint[3] = {0, 0, 0};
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

	std::ifstream list(argv[1]);
	std::string text;
	int32_t number = 0, bad = 0, drawn = 0;
	while(std::getline(list, text)) {
		text = text.substr(0, text.find('#'));
		for(auto& c : text)
			if(c == '|')
				c = ' ';
		std::istringstream in(text);
		std::string name, x, y;
		city_gen::site s;
		int32_t houses = 0, soil = 0, belief = 0, coast = 0, river = 0, land = 0, cape = 0, works = 0, camps = 0;
		float sea = 0.f;
		happenings now;
		camera c;
		look town;
		if(!(in >> name))
			continue;
		if(!(in >> s.seed >> houses >> soil >> belief >> coast >> river >> sea >> land >> cape >> now.people >> now.fort >> now.rail >> works >> camps >> x >> y >> c.distance >> c.heading >> c.pitch >> town.hour >> town.snow)) {
			std::printf("%s: not all the numbers are there\n", name.c_str());
			++bad;
			continue;
		}
		if(number++ % every != from)
			continue;
		s.houses = city_gen::style(houses);
		s.soil = city_gen::ground(soil);
		s.belief = city_gen::faith(belief);
		s.coast = coast != 0;
		s.river = river > 0;
		s.wide_river = river > 1;
		s.sea = sea * .0174533f;
		s.land = city_gen::lie(land);
		s.cape = cape != 0;
		auto t = city_gen::make(s);
		auto places = layout_of(t);
		auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
		static constexpr uint8_t nothing[4] = {0, 0, 0, 0};
		renderer gl;
		if(!gl.load(t.file.data(), t.file.size(), pic(t.land), pic(t.built), pic(t.mask), pic(t.far_land), picture{nothing, 1, 1}, {}, t.hills)) {
			std::printf("%s: %s\n", name.c_str(), gl.error().c_str());
			return 1;
		}
		auto n = size_t(std::atoi(y.c_str()));
		auto look_at = [&](std::vector<spot> const& l) {
			if(n < l.size()) {
				c.x = l[n].x;
				c.y = l[n].y;
			}
		};
		c.x = float(std::atof(x.c_str()));
		c.y = float(std::atof(y.c_str()));
		if(x == "works")
			look_at(places.works);
		else if(x == "camp")
			look_at(places.friends);
		else if(x == "quay")
			look_at(places.quay);
		else if(x == "rim")
			look_at(places.bastions);
		else if(x == "station" && n < places.rails.size()) {
			c.x = places.rails[n][0].x;
			c.y = places.rails[n][0].y;
		} else if(x == "castle") {
			c.x = t.places.castle.x;
			c.y = t.places.castle.y;
		}
		for(int32_t i = 0; i < works; ++i)
			now.works.push_back(workshop{trade(i % 6), 2 + i % 3});
		now.friends = camps;
		now.port = coast;
		now.sailing_warships = coast * 3;
		life doings;
		doings.move_to(places);
		float snow = town.snow;
		town.year = city_gen::year_of(now.people);
		town.walls = now.fort > 0 ? 1.f : 0.f;
		town.time = 20.f;
		doings.settle(town, now);
		doings.update(gl, town, now, .01f);
		town.snow = snow;
		gl.draw(w, h, c, town, many);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, many);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, whole);
		glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, whole);
		std::vector<uint8_t> out(size_t(w) * size_t(h) * 3);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, out.data());
		auto wrong = glGetError();
		bad += wrong != 0;
		++drawn;
		std::ofstream f(std::string(argv[2]) + "/" + name + ".ppm", std::ios::binary);
		f << "P6 " << w << ' ' << h << " 255\n";
		for(int32_t row = h - 1; row >= 0; --row)
			f.write(reinterpret_cast<char const*>(out.data()) + size_t(row) * size_t(w) * 3, w * 3);
		std::printf("%s: shape %d%s\n", name.c_str(), int(t.shape), wrong ? ", the graphics card complained" : "");
		gl.unload();
	}
	return bad || !drawn ? 1 : 0;
}
