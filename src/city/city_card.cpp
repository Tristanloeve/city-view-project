#include "city_card.hpp"
#include "system_state.hpp"
#include "construction.hpp"
#include "economy.hpp"
#include "economy_factory_view.hpp"
#include "economy_production.hpp"
#include "economy_stats.hpp"
#include "gui_templates.hpp"
#include "gui_tooltips.hpp"
#include "sound.hpp"
#include "text.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace city_view {

namespace {

// ---------- what the game knows ----------

struct line {
	std::string name, value;
};
struct card {
	std::string title, state_of_things;
	dcon::commodity_id goods;    // drawn beside the state of things
	std::vector<line> lines;
	dcon::factory_id explained;  // the game has a long tooltip for this one
};
constexpr size_t most_lines = 13;

std::string of_both(sys::state& state, std::string_view key, text::substitution x, text::substitution y) {
	text::substitution_map m;
	text::add_to_substitution_map(m, text::variable_type::x, x);
	text::add_to_substitution_map(m, text::variable_type::y, y);
	return text::resolve_string_substitution(state, key, m);
}

// A province has at most one factory of each type, so the type is enough to find it again, also once it is finished.
std::optional<card> factory_card(sys::state& state, dcon::province_id p, dcon::factory_type_id type) {
	auto say = [&](std::string_view key) { return text::produce_simple_string(state, key); };
	auto percent = [](float share) { return text::format_percentage(std::clamp(share, 0.f, 1.f), 0); };
	card c;
	c.title = text::produce_simple_string(state, state.world.factory_type_get_name(type));
	c.goods = state.world.factory_type_get_output(type);

	for(auto l : state.world.province_get_factory_location(p)) {
		auto f = l.get_factory();
		if(f.get_building_type() != type)
			continue;
		c.explained = f.id;
		auto upgrade = economy::factory_upgrade(state, f.id);
		float men = economy::factory_total_employment(state, f.id);
		if(upgrade.is_under_construction)
			c.state_of_things = say("alice_city_card_extended") + " " + percent(upgrade.progress);
		else if(economy::factory_is_closed(state, f.id))
			c.state_of_things = say("alice_city_card_closed");
		else
			c.state_of_things = say(men < 1.f ? "alice_city_card_empty" : "alice_city_card_open");

		auto all = economy::factory_operation::explain_everything(state, f.id);
		c.lines.push_back({say("alice_city_card_level"), text::format_float(economy::get_factory_level(state, f.id), 1)});
		c.lines.push_back({say("alice_city_card_workers"), of_both(state, "alice_city_card_of", text::int_wholenum{int32_t(std::lround(men))}, text::int_wholenum{int32_t(std::lround(f.get_size()))})});
		auto goods = text::get_name_as_string(state, c.goods);
		c.lines.push_back({of_both(state, "alice_city_card_daily", std::string_view(goods), std::monostate{}), text::format_float(f.get_output(), 2)});
		c.lines.push_back({say("alice_city_card_sold"), percent(all.output_actually_sold_ratio)});
		c.lines.push_back({say("alice_city_card_profit"), text::format_money(economy::explain_last_factory_profit(state, f.id).profit)});
		c.lines.push_back({});
		c.lines.push_back({say("alice_city_card_uses"), say("alice_city_card_found")});
		auto const& in = all.primary_inputs;
		for(uint32_t i = 0; i < in.set_size && in.commodity_type[i]; ++i)
			c.lines.push_back({text::get_name_as_string(state, in.commodity_type[i]), text::format_float(in.commodity_actual_amount[i], 2) + "  (" + percent(in.efficient_ratio[i]) + ")"});
		return c;
	}
	for(auto b : state.world.province_get_factory_construction(p)) { // not there yet
		if(b.get_type() != type)
			continue;
		float more = economy::factory_build_cost_multiplier(state, b.get_nation(), p, b.get_is_pop_project()), total = 0.f, bought = 0.f;
		auto const& goods = state.world.factory_type_get_construction_costs(type);
		c.state_of_things = say("alice_city_card_built");
		std::vector<line> needs;
		for(uint32_t i = 0; i < economy::commodity_set::set_size && goods.commodity_type[i]; ++i) {
			float need = goods.commodity_amounts[i] * more, got = b.get_purchased_goods()[i];
			total += need;
			bought += got;
			needs.push_back({text::get_name_as_string(state, goods.commodity_type[i]), of_both(state, "alice_city_card_of", text::fp_one_place{got}, text::fp_one_place{need})});
		}
		c.state_of_things += " " + percent(total > 0.f ? bought / total : 0.f);
		c.lines.push_back({say("alice_city_card_makes"), text::get_name_as_string(state, c.goods)});
		c.lines.push_back({});
		c.lines.push_back({say("alice_city_card_needs"), say("alice_city_card_delivered")});
		c.lines.insert(c.lines.end(), needs.begin(), needs.end());
		return c;
	}
	return std::nullopt; // closed down, or turned into something else
}

std::optional<card> card_of(sys::state& state, dcon::province_id p, target const& t) {
	switch(t.what) {
	case target::kind::works:
		return factory_card(state, p, dcon::factory_type_id{dcon::factory_type_id::value_base_t(t.id)});
	}
	return std::nullopt;
}

std::string name_of(sys::state& state, target const& t) {
	switch(t.what) {
	case target::kind::works:
		return text::produce_simple_string(state, state.world.factory_type_get_name(dcon::factory_type_id{dcon::factory_type_id::value_base_t(t.id)}));
	}
	return {};
}

// ---------- the window ----------

class card_row : public ui::window_element_base {
public:
	ui::simple_text_element_base* name = nullptr;
	ui::simple_text_element_base* value = nullptr;

	std::unique_ptr<ui::element_base> make_child(sys::state& state, std::string_view called, dcon::gui_def_id id) noexcept override {
		auto text = ui::make_element_by_type<ui::simple_text_element_base>(state, id);
		(called == "name" ? name : value) = text.get();
		return text;
	}
};

class card_paper : public ui::opaque_element_base { // also keeps clicks on the window away from the town
public:
	dcon::factory_id explained;

	ui::tooltip_behavior has_tooltip(sys::state&) noexcept override {
		return explained ? ui::tooltip_behavior::variable_tooltip : ui::tooltip_behavior::no_tooltip;
	}
	void update_tooltip(sys::state& state, int32_t, int32_t, text::columnar_layout& contents) noexcept override {
		if(explained && state.world.factory_is_valid(explained))
			ui::factory_stats_tooltip(state, contents, explained);
	}
};

class card_window : public ui::window_element_base {
	card_paper* paper = nullptr;
	ui::simple_text_element_base* title = nullptr;
	ui::simple_text_element_base* place = nullptr;
	ui::simple_text_element_base* state_of_things = nullptr;
	ui::image_element_base* goods = nullptr;
	std::vector<card_row*> rows;

public:
	dcon::province_id province;
	target shown;

	std::unique_ptr<ui::element_base> make_child(sys::state& state, std::string_view called, dcon::gui_def_id id) noexcept override {
		auto keep = [](auto made, auto& where) {
			where = made.get();
			return made;
		};
		if(called == "background")
			return keep(ui::make_element_by_type<card_paper>(state, id), paper);
		if(called == "title_plate")
			return ui::make_element_by_type<ui::draggable_target>(state, id);
		if(called == "close_button")
			return ui::make_element_by_type<ui::generic_close_button>(state, id);
		if(called == "title")
			return keep(ui::make_element_by_type<ui::simple_text_element_base>(state, id), title);
		if(called == "place")
			return keep(ui::make_element_by_type<ui::simple_text_element_base>(state, id), place);
		if(called == "state")
			return keep(ui::make_element_by_type<ui::simple_text_element_base>(state, id), state_of_things);
		if(called == "goods")
			return keep(ui::make_element_by_type<ui::image_element_base>(state, id), goods);
		return nullptr;
	}

	void on_create(sys::state& state) noexcept override {
		window_element_base::on_create(state);
		for(size_t i = 0; i < most_lines; ++i) {
			auto row = ui::make_element_by_type<card_row>(state, "alice_city_card_row");
			if(!row)
				break;
			row->base_data.position.y += int16_t(i * size_t(row->base_data.size.y));
			rows.push_back(row.get());
			add_child_to_front(std::move(row));
		}
	}

	void on_update(sys::state& state) noexcept override {
		auto c = card_of(state, province, shown);
		if(!c) {
			set_visible(state, false);
			return;
		}
		if(paper)
			paper->explained = c->explained;
		if(title)
			title->set_text(state, c->title);
		if(place)
			place->set_text(state, text::get_name_as_string(state, province));
		if(state_of_things)
			state_of_things->set_text(state, c->state_of_things);
		if(goods)
			goods->frame = c->goods ? int32_t(state.world.commodity_get_icon(c->goods)) : 0;
		for(size_t i = 0; i < rows.size(); ++i) {
			bool used = i < c->lines.size();
			if(rows[i]->name)
				rows[i]->name->set_text(state, used ? c->lines[i].name : std::string{});
			if(rows[i]->value)
				rows[i]->value->set_text(state, used ? c->lines[i].value : std::string{});
		}
	}
};

// ---------- the town under the mouse ----------

struct {
	renderer const* gl = nullptr;
	life const* doings = nullptr;
	card_window* window = nullptr;
	bool armed = false; // the button went down on the town and the mouse has hardly moved since
	int32_t x = 0, y = 0;
} v;

// As wide as the screen, and lets everything through but the question of what the tooltip should say
class town_layer : public ui::container_base {
	target over;

public:
	target const* under(int32_t x, int32_t y) const { // in interface units
		if(!v.gl || !v.doings)
			return nullptr;
		return target_at(v.doings->targets, v.gl->last_view(), (double(x) + .5) / std::max<double>(1., base_data.size.x), (double(y) + .5) / std::max<double>(1., base_data.size.y));
	}
	ui::message_result test_mouse(sys::state&, int32_t x, int32_t y, ui::mouse_probe_type type) noexcept override {
		if(type != ui::mouse_probe_type::tooltip)
			return ui::message_result::unseen;
		auto t = under(x, y);
		if(!t)
			return ui::message_result::unseen;
		over = *t;
		over.body = nullptr; // may not live as long as this
		return ui::message_result::consumed;
	}
	ui::tooltip_behavior has_tooltip(sys::state&) noexcept override {
		return ui::tooltip_behavior::variable_tooltip;
	}
	void tooltip_position(sys::state&, int32_t x, int32_t y, int32_t& ident, ui::urect& subrect) noexcept override {
		ident = over.id * 16 + int32_t(over.what);
		subrect.top_left = ui::xy_pair{int16_t(x - 16), int16_t(y - 16)};
		subrect.size = ui::xy_pair{32, 40};
	}
	void update_tooltip(sys::state& state, int32_t, int32_t, text::columnar_layout& contents) noexcept override {
		auto box = text::open_layout_box(contents);
		text::add_to_layout_box(state, contents, box, name_of(state, over), text::text_color::yellow);
		text::close_layout_box(contents, box);
		text::add_line(state, contents, "alice_city_card_hint");
	}
	void render(sys::state&, int32_t, int32_t) noexcept override { // the window may have been resized
		if(parent)
			base_data.size = parent->base_data.size;
	}
};
town_layer* layer = nullptr;

void click(sys::state& state, int32_t x, int32_t y) {
	if(!layer || !v.window)
		return;
	auto t = layer->under(int32_t(float(x) / state.user_settings.ui_scale), int32_t(float(y) / state.user_settings.ui_scale));
	if(!t) {
		v.window->set_visible(state, false);
		return;
	}
	sound::play_interface_sound(state, sound::get_click_sound(state), state.user_settings.interface_volume * state.user_settings.master_volume);
	v.window->shown = *t;
	v.window->shown.body = nullptr;
	if(v.window->is_visible())
		v.window->impl_on_update(state);
	else
		v.window->set_visible(state, true);
}

} // namespace

void show_cards(sys::state& state, ui::container_base& root, renderer const& gl, life const& doings, dcon::province_id p) {
	v.gl = &gl;
	v.doings = &doings;
	v.armed = false;
	if(!layer) {
		auto made = std::make_unique<town_layer>();
		layer = made.get();
		if(auto window = ui::make_element_by_type<card_window>(state, "alice_city_card")) {
			v.window = window.get();
			window->set_visible(state, false); // nothing to show yet
			made->add_child_to_front(std::move(window));
		}
		root.add_child_to_front(std::move(made));
	}
	layer->base_data.size = root.base_data.size;
	if(v.window) {
		v.window->set_visible(state, false);
		v.window->province = p;
		v.window->impl_on_reset_text(state); // the language may have changed since the last time
	}
}

bool hide_card(sys::state& state) {
	if(!v.window || !v.window->is_visible())
		return false;
	v.window->set_visible(state, false);
	return true;
}

bool card_button(sys::state& state, int32_t button, bool down, int32_t x, int32_t y) {
	auto& now = state.ui_state;
	auto at = now.relative_mouse_location;
	if(down) {
		v.armed = button == 0 && !now.under_mouse;
		v.x = x;
		v.y = y;
		if(!now.under_mouse)
			return false;
		if(button == 0) {
			now.left_mouse_hold_target = now.under_mouse;
			now.under_mouse->impl_on_lbutton_down(state, at.x, at.y, sys::key_modifiers::modifiers_none);
		}
		return true;
	}
	if(button != 0)
		return false;
	if(auto held = now.left_mouse_hold_target) {
		now.left_mouse_hold_target = nullptr;
		held->impl_on_lbutton_up(state, at.x, at.y, sys::key_modifiers::modifiers_none, held == now.under_mouse);
		return true;
	}
	if(v.armed)
		click(state, x, y);
	v.armed = false;
	return false;
}

void card_mouse_move(sys::state& state, int32_t x, int32_t y) {
	if(float(std::abs(x - v.x) + std::abs(y - v.y)) > 6.f * std::max(1.f, state.user_settings.ui_scale))
		v.armed = false; // flying, not clicking
}

} // namespace city_view
