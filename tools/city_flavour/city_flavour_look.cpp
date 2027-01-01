// Checks a flavour pack and draws its towns to PNG files, all without the game.
//   city_flavour_look check <pack> <places>
//   city_flavour_look draw <pack> <places> <output folder> <pictures.txt>
// "places" says how the game sees each province: see vinland_places.txt. Each line in the list is one picture:
//   <name> <province> <craft, or -1 for the one in places> <townspeople> <month 0-11> <hour 0-3> <fort> <rail> <gas 0/1> <landmark to look at, or -1> <distance> <heading> <pitch>
// Needs OpenGL 4.3, GLEW, GLFW and GLM to draw.
#include "city_flavour.hpp"
#include "city_life.hpp"
#include "GLFW/glfw3.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

using namespace city_view;

namespace {
constexpr int32_t wide = 1600, high = 900;

std::string read(std::string const& name) {
	std::ifstream f(name, std::ios::binary);
	return {std::istreambuf_iterator<char>(f), {}};
}

std::map<int32_t, city_gen::site> read_sites(std::string const& name, city_flavour::pack const& k) {
	std::map<int32_t, city_gen::site> all;
	std::ifstream f(name);
	for(std::string line; std::getline(f, line);) {
		std::istringstream in(line.substr(0, line.find('#')));
		int32_t id = 0, manner = 0, belief = 0, soil = 0, coast = 0, sea = 0, river = 0;
		if(!(in >> id >> manner >> belief >> soil >> coast >> sea >> river))
			continue;
		city_gen::site s;
		s.seed = uint32_t(id);
		s.houses = manner < 2 ? city_gen::style::new_world : city_gen::style::african; // as peoples.txt has it
		s.manner = city_gen::craft(manner);
		s.belief = city_gen::faith(belief);
		s.soil = city_gen::ground(soil);
		s.coast = coast != 0;
		s.sea = float(sea) * .0174533f;
		s.river = river > 0;
		s.wide_river = river > 1;
		if(auto t = k.towns.find(id); t != k.towns.end())
			for(auto const& l : t->second.landmarks)
				s.errands.push_back({city_flavour::facts_of(l.what).where, city_flavour::facts_of(l.what).room});
		all[id] = s;
	}
	return all;
}

int check(city_flavour::pack const& k, std::map<int32_t, city_gen::site> const& sites) {
	int bad = 0;
	auto expect = [&](bool good, std::string const& what) {
		if(!good) {
			std::printf("wrong: %s\n", what.c_str());
			++bad;
		}
	};
	city_flavour::pack p;
	std::string wrong;
	for(auto text : {"", "build nordic a", "needs", "needs a b", "needs a\nneeds b", "needs a\nbuild gothic b", "needs a\nbuild nordic", "needs a\nbuild nordic b b", "needs a\ntown x", "needs a\ntown 0", "needs a\ntown 5\ntown 5", "needs a\nmarket Torvet",
			"needs a\ntown 5\nmarket", "needs a\ntown 5\nland sea", "needs a\ntown 5\nlandmark tower 0", "needs a\ntown 5\nlandmark mine", "needs a\ntown 5\nlandmark mine -4", "needs a\nroofs b"})
		expect(!city_flavour::read_pack(text, p, wrong) && p.towns.empty() && p.crafts.empty(), std::string("should be turned down: ") + text);
	expect(city_flavour::read_pack("\xEF\xBB\xBF# remark\r\nneeds a\r\nbuild camp b c # more\r\ntown 7\r\nmarket Store Torv  \r\nland arctic\r\nlandmark mine 20 Den dybe  grube\r\nlandmark lighthouse 0", p, wrong), "a good pack was turned down: " + wrong);
	expect(p.crafts.size() == 2 && p.towns.size() == 1 && p.towns[7].market == "Store Torv" && p.towns[7].land == city_gen::ground::arctic && p.towns[7].landmarks.size() == 2 && p.towns[7].landmarks[0].name == "Den dybe  grube" && p.towns[7].landmarks[1].name.empty(), "a good pack was read wrongly");

	for(int32_t i = 0; i <= int32_t(city_flavour::landmark::longship_hall); ++i) { // models stay on their own ground
		auto what = city_flavour::landmark(i);
		auto const& f = city_flavour::facts_of(what);
		pile m;
		raise_landmark(m, what);
		float out = 0.f, up = 0.f, down = 0.f;
		for(auto const& c : m.corners) {
			if(!(f.where == city_gen::standing::shore && c.x > 0.f)) // jetties reach out over the water
				out = std::max(out, std::hypot(c.x, c.z) * .05f);
			up = std::max(up, c.y * .05f);
			down = std::min(down, c.y * .05f);
		}
		std::printf("%-15s %5zu corners, reaches %.0f m of %.0f, %.0f m high\n", std::string(f.word).c_str(), m.corners.size(), double(out), double(f.room), double(up));
		expect(!m.corners.empty() && out <= f.room * 1.2f && std::abs(up - f.height) < 5.f && down > -2.f, std::string(f.word) + " doesn't fit its facts");
	}

	size_t asked = 0, placed = 0;
	for(auto const& [id, t] : k.towns) {
		auto s = sites.find(id);
		if(s == sites.end()) {
			expect(false, std::to_string(id) + " is not among the places");
			continue;
		}
		auto made = city_gen::make(s->second);
		auto const& l = made.places.landmarks;
		expect(l.size() == t.landmarks.size(), std::to_string(id) + " has lost count of its landmarks");
		expect(!made.places.fires.empty() && made.places.posts.size() > 2, std::to_string(id) + " has no room for fires or guards");
		for(size_t i = 0; i < l.size(); ++i) {
			auto const& f = city_flavour::facts_of(t.landmarks[i].what);
			++asked;
			placed += bool(l[i]);
			if(!l[i])
				std::printf("%d: no room for its %s\n", id, std::string(f.word).c_str());
			for(size_t j = 0; l[i] && j < i; ++j)
				if(l[j])
					expect(std::hypot(l[i]->x - l[j]->x, l[i]->y - l[j]->y) > f.room + city_flavour::facts_of(t.landmarks[j].what).room, std::to_string(id) + " has two landmarks on one spot");
			if(l[i]) // no house may stand inside it
				for(auto const& w : made.places.works)
					expect(std::hypot(l[i]->x - w.x, l[i]->y - w.y) > f.room + 60.f, std::to_string(id) + " has a landmark on a factory's ground");
		}
	}
	std::printf("%zu towns, %zu of %zu landmarks found a place, %d wrong\n", k.towns.size(), placed, asked, bad);
	expect(placed * 100 >= asked * 97, "too many landmarks without a place");
	return bad;
}

std::vector<spot> spots(std::vector<city_gen::place> const& l) {
	std::vector<spot> r;
	for(auto const& q : l)
		r.push_back({q.x, q.y, q.turn});
	return r;
}
} // namespace

int main(int argc, char** argv) {
	std::string what = argc > 1 ? argv[1] : "";
	if(!(what == "check" && argc == 4) && !(what == "draw" && argc == 6)) {
		std::puts("see the top of city_flavour_look.cpp");
		return 2;
	}
	city_flavour::pack k;
	std::string wrong;
	if(!city_flavour::read_pack(read(argv[2]), k, wrong)) {
		std::printf("%s: %s\n", argv[2], wrong.c_str());
		return 1;
	}
	auto sites = read_sites(argv[3], k);
	if(what == "check")
		return check(k, sites) ? 1 : 0;

	if(!glfwInit())
		return 1;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	auto window = glfwCreateWindow(64, 64, "city_flavour", nullptr, nullptr);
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

	std::ifstream list(argv[5]);
	int bad = 0, drawn = 0;
	for(std::string line; std::getline(list, line);) {
		std::istringstream in(line.substr(0, line.find('#')));
		std::string name;
		int32_t province = 0, manner = 0, gas = 0, aim = -1;
		happenings h;
		look l;
		camera c;
		if(!(in >> name))
			continue;
		if(!(in >> province >> manner >> h.people >> h.month >> l.hour >> h.fort >> h.rail >> gas >> aim >> c.distance >> c.heading >> c.pitch) || !sites.count(province)) {
			std::printf("can't read: %s\n", line.c_str());
			++bad;
			continue;
		}
		auto s = sites[province];
		if(manner >= 0) {
			s.manner = city_gen::craft(manner);
			s.houses = manner == 1 ? city_gen::style::new_world : s.houses;
			s.belief = manner == 1 ? city_gen::faith::church : s.belief;
		}
		auto t = city_gen::make(s);
		layout places;
		places.works = spots(t.places.works);
		places.quay = spots(t.places.quay);
		places.bastions = spots(t.places.bastions);
		places.fires = spots(t.places.fires);
		places.posts = spots(t.places.posts);
		for(auto const& r : t.places.rails) {
			places.rails.emplace_back();
			for(auto const& q : r)
				places.rails.back().emplace_back(q.x, q.y);
		}
		for(auto const& q : t.places.lane)
			places.lane.emplace_back(q.x, q.y);
		places.wall_top = t.places.wall_top;
		places.ramparts = t.places.ramparts;
		places.mills = false;
		places.sprawling = true;
		if(auto town = k.towns.find(province); town != k.towns.end())
			for(size_t i = 0; i < t.places.landmarks.size(); ++i)
				if(auto const& at = t.places.landmarks[i])
					places.landmarks.push_back({town->second.landmarks[i].what, {at->x, at->y, at->turn}, town->second.landmarks[i].people});
		c.x = c.y = 0.f;
		if(aim >= 0 && size_t(aim) < t.places.landmarks.size() && t.places.landmarks[size_t(aim)]) {
			auto const& at = *t.places.landmarks[size_t(aim)];
			c.x = at.x;
			c.y = at.y;
			c.heading += -1.5708f - at.turn; // 0 looks it in the face
		}
		std::vector<glm::vec2> lamps;
		for(auto const& q : t.places.lamps)
			lamps.emplace_back(q.x, q.y);
		auto pic = [](city_gen::picture const& i) { return picture{i.rgba.data(), i.size, i.size}; };
		uint8_t const nothing[4] = {0, 0, 0, 0};
		renderer gl;
		if(!gl.load(t.file.data(), t.file.size(), pic(t.land), pic(t.built), pic(t.mask), pic(t.far_land), picture{nothing, 1, 1}, lamps)) {
			std::printf("%s: %s\n", name.c_str(), gl.error().c_str());
			return 1;
		}
		h.gas_light = gas != 0;
		h.colour = 0xdc4642; // Vinland's
		l.year = city_gen::year_of(h.people);
		l.walls = h.fort > 0 ? 1.f : 0.f;
		life doings;
		doings.move_to(places);
		doings.settle(l, h);
		l.time = 20.f;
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
		stbi_flip_vertically_on_write(1);
		stbi_write_png((std::string(argv[4]) + "/" + name + ".png").c_str(), wide, high, 3, px.data(), wide * 3);
		std::printf("%s: %zu landmarks\n", name.c_str(), places.landmarks.size());
		std::fflush(stdout);
		gl.unload();
		++drawn;
	}
	return bad || !drawn;
}
