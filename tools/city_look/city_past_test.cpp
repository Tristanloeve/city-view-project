// Checks what the last change of hands does to a town, without the game and without a graphics card.
// Build: c++ -std=c++20 -O1 -I src/city tools/city_look/city_past_test.cpp src/city/city_life.cpp src/city/city_landmarks.cpp
// Needs the headers of GLEW and GLM, but links with neither.
#include "city_life.hpp"
#include <cstdio>

using namespace city_view;

int32_t made = 0;
int32_t renderer::set_model(int32_t id, pile const&) { return id < 0 ? made++ : id; } // all that city_life asks of it

int main() {
	int32_t bad = 0;
	auto expect = [&](bool good, char const* what) {
		if(!good) {
			std::printf("wrong: %s\n", what);
			++bad;
		}
	};
	layout l;
	for(int32_t i = 0; i < 10; ++i)
		l.fires.push_back({float(i) * 140.f, 50.f, 0.f});
	for(int32_t i = 0; i < 6; ++i)
		l.posts.push_back({float(i) * 90.f, -50.f, 0.f});

	struct seen { float hurt = 0.f; size_t things = 0, smoke = 0; int32_t scars = 0; };
	auto at = [&](happenings const& h, layout const& where) {
		renderer gl;
		life doings;
		look town;
		doings.move_to(where);
		doings.settle(town, h);
		doings.update(gl, town, h, .01f);
		seen s;
		for(auto const& q : town.scars) {
			s.hurt += q.w;
			s.scars += q.w > 0.f;
			expect(q.w >= 0.f && q.w <= 1.f, "a scar between 0 and 1");
		}
		s.things = gl.things.size();
		s.smoke = gl.smoke.size();
		return s;
	};
	auto won = [](float years, bool foreign) {
		happenings h;
		h.past.conquest = h.past.handover = years;
		h.past.grip = 1.f - years / 20.f;
		h.past.foreign = foreign;
		return h;
	};
	auto calm = at(happenings{}, l);
	expect(calm.scars == 0 && calm.smoke == 0, "a town without a past has no traces");

	float before = 1e9f;
	for(float y = 0.f; y < 20.f; y += .25f) {
		auto s = at(won(y, true), l);
		expect(s.hurt <= before, "ruins only ever get fewer");
		before = s.hurt;
		expect((s.scars > 0) == (y < 6.f), "ruins for six years");
	}
	expect(at(won(0.f, true), l).scars == 10, "every block burnt at first");
	expect(at(won(0.f, true), l).things == calm.things + 12, "six posts, each with guards and a flag");
	expect(at(won(0.f, true), l).smoke > 0, "new ruins smoke");
	expect(at(won(10.f, true), l).things == calm.things + 6, "half the posts after ten years");
	expect(at(won(19.9f, true), l).things == calm.things + 2, "one post at the last");
	expect(at(won(1.f, false), l).things > at(won(1.f, false), layout{}).things, "an old owner hoists the flag");
	expect(at(won(7.f, false), l).things == calm.things, "and nothing is left of it later");

	happenings sold;
	sold.past.handover = 1.f;
	expect(at(sold, l).scars == 0 && at(sold, l).things == calm.things + 3, "a peaceful change gives building and no ruins");
	sold.past.handover = 3.f;
	expect(at(sold, l).things == calm.things, "and is done after two years");

	happenings torn;
	torn.past.war_torn = true;
	expect(at(torn, l).scars > 0, "war_torn gives ruins");

	auto held = happenings{};
	held.taken = true;
	expect(at(held, l).things == calm.things + 12, "an enemy who holds the town has guards");
	held.rebels = true;
	expect(at(held, l).things == calm.things, "rebels have none");

	auto small = l;
	small.sprawling = true;
	auto h = won(0.f, true);
	h.people = 2000.f;
	expect(at(h, small).scars > 0 && at(h, small).scars < 10, "no ruins outside a small town");
	expect(at(won(0.f, true), layout{}).scars == 0, "a town without places for it copes");

	{ // while the view is open it changes smoothly, and ends up at the same
		renderer gl;
		life doings;
		look town;
		doings.move_to(l);
		doings.settle(town, happenings{});
		doings.update(gl, town, won(0.f, true), .02f);
		expect(town.scars[0].w > 0.f && town.scars[0].w < .2f, "ruins come gradually");
		for(int32_t i = 0; i < 600; ++i)
			doings.update(gl, town, won(0.f, true), .02f);
		expect(town.scars[0].w == 1.f, "and in full");
		for(int32_t i = 0; i < 600; ++i)
			doings.update(gl, town, happenings{}, .02f);
		expect(town.scars[0].w == 0.f, "and go away");
	}
	std::puts(bad ? "FAILED" : "all good");
	return bad ? 1 : 0;
}
