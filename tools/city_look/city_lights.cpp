// Draws the lights of a town to PNG files without the game, from a list so that one run can make many.
// city_look.cpp beside it draws what a conquest leaves behind, from a fixed spot.
//   city_lights <assets/city> <output folder> <pictures.txt>
// Each line in the list is one picture:
//   <name> <province, or 0 for an invented town> <seed> <year> <walls 0/1> <hour 0-3> <light> <east> <north> <distance> <heading> <pitch> [years since a conquest]
// where light is dark, gas, bulbs or electric. Needs OpenGL 4.3, GLEW, GLFW and GLM.
#include "city_gen.hpp"
#include "city_life.hpp"
#include "GLFW/glfw3.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

using namespace city_view;

namespace {
constexpr int32_t wide = 1600, high = 900;

std::string read(std::string const& name) {
	std::ifstream f(name, std::ios::binary);
	return {std::istreambuf_iterator<char>(f), {}};
}

bool load(renderer& gl, std::string const& folder, int32_t province, uint32_t seed, layout& places) {
	places = layout{};
	std::vector<glm::vec2> lamps;
	if(!province) {
		city_gen::site s;
		s.seed = seed;
		s.houses = city_gen::style(seed % 7);
		s.coast = true;
		s.river = true;
		s.land = city_gen::lie(seed / 10 % 4);
		auto t = city_gen::make(s);
		for(auto const& q : t.places.lamps)
			lamps.emplace_back(q.x, q.y);
		for(auto const& q : t.places.fires)
			places.fires.push_back({q.x, q.y, q.turn});
		for(auto const& q : t.places.posts)
			places.posts.push_back({q.x, q.y, q.turn});
		places.mills = false;
		places.hills = t.hills;
		std::printf("seed %u: %zu lamps\n", seed, lamps.size());
		auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
		uint8_t const nothing[4] = {0, 0, 0, 0};
		return !lamps.empty() && gl.load(t.file.data(), t.file.size(), pic(t.land), pic(t.built), pic(t.mask), pic(t.far_land), picture{nothing, 1, 1}, lamps, t.hills);
	}
	auto base = folder + "/" + std::to_string(province);
	std::string wrong;
	if(!read_lamps(read(base + "_lamps.txt"), lamps, wrong) || !read_places(read(base + "_places.txt"), places, wrong)) {
		std::printf("%s\n", wrong.c_str());
		return false;
	}
	std::printf("%d: %zu lamps\n", province, lamps.size());
	picture p[5];
	char const* const endings[5] = {"_land.png", "_town.png", "_mask.png", "_far.png", "_zones.png"};
	for(int i = 0; i < 5; ++i) {
		int w = 0, h = 0, n = 0;
		p[i].rgba = stbi_load((base + endings[i]).c_str(), &w, &h, &n, 4);
		p[i].w = w;
		p[i].h = h;
		if(!p[i].rgba)
			return false;
	}
	auto file = read(base + ".city");
	bool good = gl.load(file.data(), file.size(), p[0], p[1], p[2], p[3], p[4], lamps);
	for(auto& q : p)
		stbi_image_free(const_cast<uint8_t*>(q.rgba));
	return good;
}
} // namespace

int main(int argc, char** argv) {
	if(argc != 4) {
		std::puts("city_lights <assets/city> <output folder> <pictures.txt>");
		return 2;
	}
	if(!glfwInit())
		return 1;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	auto window = glfwCreateWindow(64, 64, "city_lights", nullptr, nullptr);
	if(!window) {
		std::puts("no OpenGL 4.3 here");
		return 1;
	}
	glfwMakeContextCurrent(window);
	glewExperimental = GL_TRUE;
	glewInit();
	while(glGetError() != GL_NO_ERROR) { }

	GLuint frame = 0, buffers[2] = {0, 0};
	glGenFramebuffers(1, &frame);
	glGenRenderbuffers(2, buffers);
	glBindFramebuffer(GL_FRAMEBUFFER, frame);
	glBindRenderbuffer(GL_RENDERBUFFER, buffers[0]);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, wide, high);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, buffers[0]);
	glBindRenderbuffer(GL_RENDERBUFFER, buffers[1]);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, wide, high);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, buffers[1]);

	renderer gl;
	layout places;
	int32_t shown = -1;
	uint32_t shown_seed = 0;
	std::ifstream list(argv[3]);
	int bad = 0, drawn = 0;
	for(std::string line; std::getline(list, line);) {
		std::istringstream in(line.substr(0, line.find('#')));
		std::string name, light;
		int32_t province = 0;
		uint32_t seed = 0;
		look l;
		camera c;
		if(!(in >> name))
			continue;
		if(!(in >> province >> seed >> l.year >> l.walls >> l.hour >> light >> c.x >> c.y >> c.distance >> c.heading >> c.pitch)) {
			std::printf("can't read: %s\n", line.c_str());
			++bad;
			continue;
		}
		if(shown != province || shown_seed != seed) {
			if(!load(gl, argv[1], province, seed, places)) {
				std::printf("%s: could not load the town. %s\n", name.c_str(), gl.error().c_str());
				return 1;
			}
			shown = province;
			shown_seed = seed;
		}
		happenings h;
		h.gas_light = light == "gas" || light == "bulbs";
		h.light_bulbs = light == "bulbs";
		h.electric_light = light == "electric";
		float years = -1.f;
		if(in >> years) { // and nothing if the line ends here
			h.past.conquest = h.past.handover = years;
			h.past.grip = std::max(0.f, 1.f - years / 20.f);
			h.past.foreign = years < 20.f;
		}
		h.fort = l.walls > .5f ? 1 : 0;
		life doings;
		doings.move_to(places);
		doings.settle(l, h);
		doings.update(gl, l, h, .01f);
		for(int i = 0; i < 90; ++i) // the sky changes slowly, so let it get there in a tiny picture first
			gl.draw(8, 8, c, l, frame);
		gl.draw(wide, high, c, l, frame);
		if(auto e = glGetError(); e != GL_NO_ERROR) {
			std::printf("%s: OpenGL error %x\n", name.c_str(), e);
			++bad;
		}
		std::vector<uint8_t> px(size_t(wide) * high * 3);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, wide, high, GL_RGB, GL_UNSIGNED_BYTE, px.data());
		double sum = 0.;
		for(auto v : px)
			sum += v;
		stbi_flip_vertically_on_write(1);
		stbi_write_png((std::string(argv[2]) + "/" + name + ".png").c_str(), wide, high, 3, px.data(), wide * 3);
		std::printf("%s: average brightness %.1f\n", name.c_str(), sum / double(px.size()));
		std::fflush(stdout);
		++drawn;
	}
	return bad || !drawn;
}
