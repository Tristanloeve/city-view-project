#pragma once
// The last steps of the picture: soft shade in corners, glow around bright things, haze and the colours of film.
// The town is drawn into a picture with more light in it than a screen can show, and "develop" turns that into
// what the player sees. Knows nothing about the game or about towns.
#include <string>
#include "glew.h"
#include "glm/glm.hpp"

namespace city_view {

// vec3 film(vec3 light, float night): from light to the colours of the screen. Part of every shader that may draw
// straight to the screen, so that the simple picture has the same colours as the fine one.
extern char const* const film_fn;

struct daylight {
	glm::vec3 sun_dir, sun, sky_top, sky_low; // sun and sky as light, not as screen colours
	float night = 0.f, fog_near = 1000.f, fog_far = 9000.f;
};

class darkroom {
public:
	// Gives the framebuffer to draw the town into, with as many samples per pixel as the target has.
	// 0 if the graphics card can't do it: then draw straight to the target, with film() in the shaders.
	GLuint open(int32_t width, int32_t height, GLuint target);
	void develop(GLuint target, glm::mat4 const& view, glm::mat4 const& vp, glm::vec3 eye, daylight const& d);
	void unload();
	std::string const& error() const { // for the test program, the game simply uses the simple picture
		return message;
	}

private:
	struct sheet {
		GLuint fbo = 0, tex = 0;
		int32_t w = 0, h = 0;
	};
	bool make(sheet& s, int32_t w, int32_t h, GLenum format);
	void drop_sheets();
	GLuint program(char const* fs);
	void pass(sheet const& to, GLuint from, GLuint p);
	void blur(sheet& s, sheet& spare, float step);
	sheet whole, shade, shade2, glow, glow2, wide, wide2;
	GLuint depth = 0, many_fbo = 0, many_colour = 0, many_depth = 0;
	GLuint p_shade = 0, p_blur = 0, p_bright = 0, p_last = 0, empty_vao = 0;
	int32_t samples = -1;
	bool broken = false;
	std::string message;
};

} // namespace city_view
