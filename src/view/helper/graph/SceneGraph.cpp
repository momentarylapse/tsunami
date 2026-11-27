/*
 * SceneGraph.cpp
 *
 *  Created on: 08.06.2019
 *      Author: michi
 */

#include "SceneGraph.h"
#include "../../HoverData.h"
#include "../../MouseDelayPlanner.h"
#include "../../../lib/hui/config.h"
#include "../../../lib/hui/Event.h"
#include "../../../lib/hui/hui.h"

namespace scenegraph {

SceneGraph::SceneGraph() {
	align.horizontal = AlignData::Mode::Fill;
	align.vertical = AlignData::Mode::Fill;
	__m = {-1, -1};
	mdp = new MouseDelayPlanner(this);
	set_perf_name("graph");

	show_debug = hui::config.get_bool("scene-graph.debug", false);
}

void SceneGraph::update_hover(const vec2& m) {
	hover = get_hover_data(m);
}

bool SceneGraph::on_left_button_down(const vec2 &m) {
	set_mouse(m);
	update_hover(m);

	if (panel->get_event()->just_focused)
		if (!allow_handle_click_when_gaining_focus())
			return true;

	set_current(hover);

	auto nodes = collect_children_down();
	for (auto *c: nodes) {
		if (c->is_cur_hover()) {
			const auto mm = pixel_to_local(m);
			if (c->on_left_button_down(mm))
				return true;
		}
	}
	return false;
}

bool SceneGraph::on_left_button_up(const vec2 &m) {
	set_mouse(m);
	mdp->finish(m);
	hover = get_hover_data(m);

	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->is_cur_hover()) {
			const auto mm = pixel_to_local(m);
			if (c->on_left_button_up(mm))
				return true;
	}
	return false;
}

bool SceneGraph::on_left_double_click(const vec2 &m) {
	set_mouse(m);
	update_hover(m);
	set_current(hover);

	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->is_cur_hover()) {
			const auto mm = pixel_to_local(m);
			if (c->on_left_double_click(mm))
				return true;
	}
	return false;
}

bool SceneGraph::on_right_button_down(const vec2 &m) {
	set_mouse(m);
	update_hover(m);
	set_current(hover);

	auto nodes = collect_children_down();
	for (auto *c: nodes) {
		const auto mm = c->pixel_to_local(m);
		if (c->has_hover(mm))
			if (c->on_right_button_down(mm))
				return true;
	}
	return false;
}

bool SceneGraph::on_right_button_up(const vec2 &m) {
	set_mouse(m);
	update_hover(m);

	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->has_hover(m))
			if (c->on_right_button_up(m))
				return true;
	return false;
}

bool SceneGraph::on_mouse_move(const vec2 &m) {
	set_mouse(m);

	if (!mdp->update(m, panel->get_event()->d)) {
		update_hover(m);

		auto nodes = collect_children_down();
		for (auto *c: nodes)
			if (c->is_cur_hover()) {
				const auto mm = c->pixel_to_local(m);
				if (c->on_mouse_move(mm))
					return true;
			}
	}
	return false;
}

bool SceneGraph::on_mouse_wheel(const vec2 &d) {
	//set_mouse(m);
	//hover = get_hover_data(m);
	//set_current(hover);

	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->is_cur_hover())
			if (c->on_mouse_wheel(d))
				return true;
	return false;
}

bool SceneGraph::on_key_down(int key) {
	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->on_key_down(key))
			return true;
	return false;
}

bool SceneGraph::on_key_up(int key) {
	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->on_key_up(key))
			return true;
	return false;
}

bool SceneGraph::on_gesture(const string &id, const vec2 &m, const vec2 &param) {
	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->has_hover(m))
			if (c->on_gesture(id, m, param))
				return true;
	return false;
}

bool SceneGraph::allow_handle_click_when_gaining_focus() const {
	auto nodes = collect_children_down();
	for (auto *c: nodes)
		if (c->is_cur_hover_non_recursive())
			return c->allow_handle_click_when_gaining_focus();
	return false;
}

tsunami::HoverData SceneGraph::get_hover_data(const vec2 &m) {
	auto nodes = collect_children_down();

	for (auto *c: nodes) {
		const auto mm = c->pixel_to_local(m);
		if (c->has_hover(mm))
			return c->get_hover_data(mm);
	}

	return {};
}

string SceneGraph::get_tip() const {
	auto nodes = collect_children_down();

	for (auto *c: nodes)
		if (c->is_cur_hover_non_recursive())
			return c->get_tip();
	return "";
}

void SceneGraph::on_draw(Painter *p) {
	//auto xxx = p->clip();
	//p->set_clip(area);

	/*auto nodes = collect_children_up();
	for (auto *n: nodes) {
		//p->set_clip(area and n->area);
		n->on_draw(p);
	}
	p->set_clip(xxx);*/

	//if (mdp->acting())
	//	mdp->action->on_draw_post(p);
}

void SceneGraph::draw(Painter *p) {
	auto xxx = p->clip();
	p->set_clip(area);

	draw_recursive(p);
	p->set_clip(xxx);

	if (mdp->acting())
		mdp->action->on_draw_post(p);
}

void SceneGraph::set_mouse(const vec2 &_m) {
	__m = _m;
	//select_xor = win->get_key(hui::KEY_CONTROL);
}

void SceneGraph::set_current(const tsunami::HoverData &h) {
	cur_selection = h;
	out_current_changed();
}

void SceneGraph::_mdp_prepare(MouseDelayAction *a, const vec2 &m) {
	mdp->prepare(a, m);
}

void SceneGraph::_mdp_run(MouseDelayAction *a, const vec2 &m) {
	mdp->prepare(a, m);
	mdp->start_acting(m);
}

class MouseDelayActionWrapper : public MouseDelayAction {
public:
	std::function<void(const vec2&)> callback;
	explicit MouseDelayActionWrapper(std::function<void(const vec2&)> c) { callback = c; }
	void on_update(const vec2 &m) override {
		callback(m);
		scene_graph->out_redraw();
	}
};

void SceneGraph::_mdp_prepare(MouseCallback update, const vec2 &m) {
	mdp->prepare(new MouseDelayActionWrapper(update), m);
}

void SceneGraph::integrate(hui::Panel *_panel, const string &id, std::function<void(Painter *)> custom_draw, bool fill) {
	panel = _panel;
	if (fill) {
		for (auto c: weak(children)) {
			c->align.horizontal = Node::AlignData::Mode::Fill;
			c->align.vertical = Node::AlignData::Mode::Fill;
		}
	}

	out_redraw >> create_sink([this, _id = id] {
		panel->redraw(_id);
	});
	panel->event_xp(id, "hui:draw", [this, custom_draw] (Painter* p) {
		if (custom_draw) {
			custom_draw(p);
		} else {
			update_geometry_recursive(p->area());
			draw(p);
		}
	});
	panel->event_x(id, hui::EventID::LEFT_BUTTON_DOWN, [this] {
		on_left_button_down(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::LEFT_BUTTON_UP, [this] {
		on_left_button_up(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::LEFT_DOUBLE_CLICK, [this] {
		on_left_double_click(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::RIGHT_BUTTON_DOWN, [this] {
		on_right_button_down(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::RIGHT_BUTTON_UP, [this] {
		on_right_button_up(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::MOUSE_WHEEL, [this] {
		on_mouse_wheel(panel->get_event()->scroll);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::MOUSE_MOVE, [this] {
		on_mouse_move(panel->get_event()->m);
		request_redraw();
	});
	panel->event_x(id, hui::EventID::MOUSE_LEAVE, [this] {
		hover.type = tsunami::HoverData::Type::None;
		hover.node = nullptr;
		request_redraw();
	});
	panel->event_x(id, hui::EventID::KEY_DOWN, [this] {
		on_key_down(panel->get_event()->key_code);
	});
	panel->event_x(id, hui::EventID::KEY_UP, [this] {
		on_key_up(panel->get_event()->key_code);
	});
	panel->event_x(id, hui::EventID::GESTURE_ZOOM_BEGIN, [this] {
		on_gesture(hui::EventID::GESTURE_ZOOM_BEGIN, panel->get_event()->m, panel->get_event()->scroll);
	});
	panel->event_x(id, hui::EventID::GESTURE_ZOOM, [this] {
		on_gesture(hui::EventID::GESTURE_ZOOM, panel->get_event()->m, panel->get_event()->scroll);
	});
	panel->event_x(id, hui::EventID::GESTURE_ZOOM_END, [this] {
		on_gesture(hui::EventID::GESTURE_ZOOM_END, panel->get_event()->m, panel->get_event()->scroll);
	});
	panel->event_x(id, hui::EventID::GESTURE_DRAG_BEGIN, [this] {
		on_gesture(hui::EventID::GESTURE_DRAG_BEGIN, panel->get_event()->m, panel->get_event()->scroll);
	});
	panel->event_x(id, hui::EventID::GESTURE_DRAG, [this] {
		on_gesture(hui::EventID::GESTURE_DRAG, panel->get_event()->m, panel->get_event()->scroll);
	});
	panel->event_x(id, hui::EventID::GESTURE_DRAG_END, [this] {
		on_gesture(hui::EventID::GESTURE_DRAG_END, panel->get_event()->m, panel->get_event()->scroll);
	});
}

SceneGraph *SceneGraph::create_integrated(hui::Panel *panel, const string &id, Node *node, const string &perf_name, std::function<void(Painter *)> custom_draw, bool fill) {
	auto graph = new SceneGraph();
	graph->set_perf_name(perf_name);
	graph->add_child(node);

	graph->integrate(panel, id, custom_draw, fill);
	return graph;
}

}
