#include "city_light.hpp"
#include <algorithm>
#include "glm/gtc/type_ptr.hpp"

namespace city_view {

char const* const film_fn = R"(
vec3 curve(vec3 x) { return clamp(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0., 1.); }
vec3 film(vec3 c, float dark) {
	float l = dot(c, vec3(.2126, .7152, .0722)), expo = mix(1.06, 1.3, smoothstep(.55, 1., dark));
	c = mix(vec3(l), c, mix(1.06, .98, dark)) * expo; c = max(c * mix(vec3(.96, .99, 1.05), vec3(1.01, 1., .99), smoothstep(.02, .5, l * expo)), vec3(0.));
	float most = max(c.r, max(c.g, c.b)) + 1e-6; c = mix(curve(c), c / most * curve(vec3(most)), .8); // mostly by its brightest colour, or red tiles turn orange
	c = mix(c * 12.92, 1.055 * pow(c, vec3(1. / 2.4)) - .055, step(.0031308, c));
	return mix(c, c * c * (3. - 2. * c), .15);
}
)";

namespace {
char const* const head = "#version 430 core\n";
char const* const cover_vs = R"(
out vec2 uv;
void main() { uv = vec2(gl_VertexID == 1 ? 2. : 0., gl_VertexID == 2 ? 2. : 0.); gl_Position = vec4(uv * 2. - 1., 0., 1.); }
)";

// How much of the sky each spot sees: looks at the depth of the picture around it
char const* const shade_fs = R"(
in vec2 uv; out vec4 o;
uniform sampler2D depth; uniform mat4 inv, lens; uniform vec2 pixel;
vec3 at(vec2 q) { vec4 p = inv * vec4(vec3(q, texture(depth, q).r) * 2. - 1., 1.); return p.xyz / p.w; }
void main() {
	vec3 p = at(uv); if(-p.z > 6000.) { o = vec4(1.); return; }
	vec3 r = at(uv + vec2(pixel.x, 0.)) - p, l = p - at(uv - vec2(pixel.x, 0.)), t = at(uv + vec2(0., pixel.y)) - p, b = p - at(uv - vec2(0., pixel.y));
	vec3 n = normalize(cross(abs(r.z) < abs(l.z) ? r : l, abs(t.z) < abs(b.z) ? t : b));
	const float reach = 9.; // metres
	float size = clamp(reach * lens[1][1] / -p.z * .5, pixel.y * 2., .12), dark = 0.;
	float turn = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) * 6.283;
	for(int i = 0; i < 16; ++i) {
		float k = (float(i) + .5) / 16., a = turn + float(i) * 2.4;
		vec3 d = at(uv + vec2(cos(a) * pixel.x / pixel.y, sin(a)) * size * sqrt(k)) - p; float len = length(d);
		dark += max(dot(d / max(len, .001), n) - .08, 0.) / (1. + len * len / (reach * reach) * 1.5);
	}
	o = vec4(clamp(1. - dark / 16. * 2.1, 0., 1.));
}
)";
char const* const blur_fs = R"(
in vec2 uv; out vec4 o; uniform sampler2D from; uniform vec2 step_by;
void main() {
	o = texture(from, uv) * .227 + (texture(from, uv + step_by * 1.385) + texture(from, uv - step_by * 1.385)) * .3162 + (texture(from, uv + step_by * 3.231) + texture(from, uv - step_by * 3.231)) * .0703;
}
)";
char const* const bright_fs = R"(
in vec2 uv; out vec4 o; uniform sampler2D from; uniform float night;
void main() { vec3 c = min(texture(from, uv).rgb, vec3(6.)); o = vec4(c * smoothstep(mix(1.1, .3, night), mix(2.2, .9, night), max(c.r, max(c.g, c.b))), 1.); }
)";
char const* const last_fs = R"(
in vec2 uv; out vec4 o;
uniform sampler2D from, depth, shade, glow, wide; uniform mat4 inv; uniform vec3 eye, sun_dir, sun, sky_top, sky_low; uniform float night, fog_near, fog_far;
void main() {
	vec3 c = texture(from, uv).rgb; float z = texture(depth, uv).r;
	vec4 p = inv * vec4(vec3(uv, z) * 2. - 1., 1.); vec3 w = p.xyz / p.w, d = w - eye; float far = length(d); d /= far; float clear = 1. - smoothstep(fog_near, fog_far, far); // beyond the fog there is only sky
	c *= mix(1., texture(shade, uv).r, .9 * clear * (1. - smoothstep(3000., 5500., far)));
	float towards = pow(max(dot(d, sun_dir), 0.), 6.), haze = clear * (1. - exp(-far * .00005 * (.35 + .65 * exp(-max(w.y, 0.) / 60.))));
	c = mix(c, mix(mix(sky_low, sky_top, .3), sky_low * .8 + sun * .55, towards), haze * .7);
	c += (texture(glow, uv).rgb * .55 + texture(wide, uv).rgb * .6) * mix(.5, .9, night) + sun * towards * .05 * (1. - night);
	c = film(c, night); vec2 e = uv - .5; c *= 1. - .3 * dot(e, e); // and a grain too fine to see, or the sky gets stripes
	o = vec4(c + (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) - .5) / 255., 1.);
}
)";

GLint where(GLuint p, char const* n) { return glGetUniformLocation(p, n); }
void give(GLuint p, char const* n, glm::vec3 v) { glUniform3fv(where(p, n), 1, glm::value_ptr(v)); }
void give(GLuint p, char const* n, glm::mat4 const& m) { glUniformMatrix4fv(where(p, n), 1, GL_FALSE, glm::value_ptr(m)); }
void hang(GLuint p, char const* n, GLuint texture, int32_t unit) {
	glActiveTexture(GLenum(GL_TEXTURE0 + unit));
	glBindTexture(GL_TEXTURE_2D, texture);
	glUniform1i(where(p, n), unit);
}
} // namespace

GLuint darkroom::program(char const* fs) {
	auto one = [&](GLenum kind, std::string const& src) {
		auto s = glCreateShader(kind);
		auto t = src.c_str();
		glShaderSource(s, 1, &t, nullptr);
		glCompileShader(s);
		GLint ok = 0;
		glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
		if(!ok) {
			char log[2048];
			glGetShaderInfoLog(s, 2048, nullptr, log);
			message += log;
		}
		return s;
	};
	auto a = one(GL_VERTEX_SHADER, std::string(head) + cover_vs), b = one(GL_FRAGMENT_SHADER, std::string(head) + film_fn + fs);
	auto p = glCreateProgram();
	glAttachShader(p, a);
	glAttachShader(p, b);
	glLinkProgram(p);
	GLint ok = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if(!ok) {
		char log[2048];
		glGetProgramInfoLog(p, 2048, nullptr, log);
		message += log;
	}
	glDeleteShader(a);
	glDeleteShader(b);
	return p;
}

bool darkroom::make(sheet& s, int32_t w, int32_t h, GLenum format) {
	s.w = std::max(1, w);
	s.h = std::max(1, h);
	glGenTextures(1, &s.tex);
	glBindTexture(GL_TEXTURE_2D, s.tex);
	glTexStorage2D(GL_TEXTURE_2D, 1, format, s.w, s.h);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glGenFramebuffers(1, &s.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.tex, 0);
	return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

GLuint darkroom::open(int32_t width, int32_t height, GLuint target) {
	if(broken)
		return 0;
	GLint old = 0, wanted = 0;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old);
	glBindFramebuffer(GL_FRAMEBUFFER, target);
	glGetIntegerv(GL_SAMPLES, &wanted);
	glBindFramebuffer(GL_FRAMEBUFFER, GLuint(old));
	if(!p_last) {
		p_shade = program(shade_fs);
		p_blur = program(blur_fs);
		p_bright = program(bright_fs);
		p_last = program(last_fs);
		glGenVertexArrays(1, &empty_vao);
	}
	if(width != whole.w || height != whole.h || wanted != samples) {
		drop_sheets();
		samples = wanted;
		bool fine = make(whole, width, height, GL_RGBA16F);
		glGenTextures(1, &depth);
		glBindTexture(GL_TEXTURE_2D, depth);
		glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT24, width, height);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
		fine = fine && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if(samples > 1) {
			glGenRenderbuffers(1, &many_colour);
			glBindRenderbuffer(GL_RENDERBUFFER, many_colour);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, width, height);
			glGenRenderbuffers(1, &many_depth);
			glBindRenderbuffer(GL_RENDERBUFFER, many_depth);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
			glBindRenderbuffer(GL_RENDERBUFFER, 0);
			glGenFramebuffers(1, &many_fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, many_fbo);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, many_colour);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, many_depth);
			fine = fine && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		}
		for(auto s : {&shade, &shade2})
			fine = make(*s, width, height, GL_R8) && fine;
		for(auto s : {&glow, &glow2})
			fine = make(*s, width / 4, height / 4, GL_RGBA16F) && fine;
		for(auto s : {&wide, &wide2})
			fine = make(*s, width / 16, height / 16, GL_RGBA16F) && fine;
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, GLuint(old));
		if(!fine)
			message += "the framebuffers for the fine picture are not complete";
	}
	if(!message.empty()) {
		unload();
		broken = true;
		return 0;
	}
	return samples > 1 ? many_fbo : whole.fbo;
}

void darkroom::pass(sheet const& to, GLuint from, GLuint p) {
	glBindFramebuffer(GL_FRAMEBUFFER, to.fbo);
	glViewport(0, 0, to.w, to.h);
	hang(p, "from", from, 0);
	glDrawArrays(GL_TRIANGLES, 0, 3);
}

void darkroom::blur(sheet& s, sheet& spare, float step) {
	glUseProgram(p_blur);
	glUniform2f(where(p_blur, "step_by"), step / float(s.w), 0.f);
	pass(spare, s.tex, p_blur);
	glUniform2f(where(p_blur, "step_by"), 0.f, step / float(s.h));
	pass(s, spare.tex, p_blur);
}

void darkroom::develop(GLuint target, glm::mat4 const& view, glm::mat4 const& vp, glm::vec3 eye, daylight const& d) {
	if(samples > 1) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, many_fbo);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, whole.fbo);
		glBlitFramebuffer(0, 0, whole.w, whole.h, 0, 0, whole.w, whole.h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	}
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glBindVertexArray(empty_vao);

	auto lens = vp * glm::inverse(view);
	glUseProgram(p_shade);
	give(p_shade, "inv", glm::inverse(lens));
	give(p_shade, "lens", lens);
	glUniform2f(where(p_shade, "pixel"), 1.f / float(whole.w), 1.f / float(whole.h));
	hang(p_shade, "depth", depth, 1);
	pass(shade, 0, p_shade);
	blur(shade, shade2, 1.f);

	glUseProgram(p_bright);
	glUniform1f(where(p_bright, "night"), d.night);
	pass(glow, whole.tex, p_bright);
	blur(glow, glow2, 1.f);
	blur(glow, glow2, 2.f);
	glUseProgram(p_blur);
	glUniform2f(where(p_blur, "step_by"), 2.f / float(glow.w), 0.f);
	pass(wide, glow.tex, p_blur);
	for(float s : {1.f, 2.f, 3.f})
		blur(wide, wide2, s);

	glUseProgram(p_last);
	give(p_last, "inv", glm::inverse(vp));
	give(p_last, "eye", eye);
	give(p_last, "sun_dir", d.sun_dir);
	give(p_last, "sun", d.sun);
	give(p_last, "sky_top", d.sky_top);
	give(p_last, "sky_low", d.sky_low);
	glUniform1f(where(p_last, "night"), d.night);
	glUniform1f(where(p_last, "fog_near"), d.fog_near);
	glUniform1f(where(p_last, "fog_far"), d.fog_far);
	hang(p_last, "depth", depth, 1);
	hang(p_last, "shade", shade.tex, 2);
	hang(p_last, "glow", glow.tex, 3);
	hang(p_last, "wide", wide.tex, 4);
	hang(p_last, "from", whole.tex, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, target);
	glViewport(0, 0, whole.w, whole.h);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	for(int32_t i = 4; i >= 0; --i) {
		glActiveTexture(GLenum(GL_TEXTURE0 + i));
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glBindVertexArray(0);
	glUseProgram(0);
	glEnable(GL_DEPTH_TEST);
}

void darkroom::drop_sheets() {
	for(auto s : {&whole, &shade, &shade2, &glow, &glow2, &wide, &wide2}) {
		if(s->fbo)
			glDeleteFramebuffers(1, &s->fbo);
		if(s->tex)
			glDeleteTextures(1, &s->tex);
		*s = sheet{};
	}
	if(depth)
		glDeleteTextures(1, &depth);
	if(many_fbo)
		glDeleteFramebuffers(1, &many_fbo);
	for(auto b : {&many_colour, &many_depth}) {
		if(*b)
			glDeleteRenderbuffers(1, b);
		*b = 0;
	}
	depth = many_fbo = 0;
	samples = -1;
}

void darkroom::unload() {
	drop_sheets();
	for(auto p : {&p_shade, &p_blur, &p_bright, &p_last}) {
		if(*p)
			glDeleteProgram(*p);
		*p = 0;
	}
	if(empty_vao)
		glDeleteVertexArrays(1, &empty_vao);
	empty_vao = 0;
}

} // namespace city_view
