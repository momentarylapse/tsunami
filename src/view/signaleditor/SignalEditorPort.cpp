/*
 * SignalEditorPort.cpp
 *
 *  Created on: Apr 13, 2021
 *      Author: michi
 */


#include "SignalEditorPort.h"

#include "Session.h"
#include "SignalEditorTab.h"
#include "../MouseDelayPlanner.h"
#include "../ColorScheme.h"
#include "../helper/graph/SceneGraph.h"
#include "../audioview/AudioView.h"
#include "../../data/base.h"
#include "../../module/SignalChain.h"
#include "../../lib/hui/Event.h"
#include "../../lib/hui/language.h"
#include "../../lib/image/Painter.h"

namespace tsunami {

const float HOVER_RADIUS = 20;



class MouseDelayCableCreate : public scenegraph::MouseDelayAction {
public:
	SignalEditorTab *tab;
	SignalEditorModulePort *port;
	SignalEditorModulePort *target = nullptr;
	MouseDelayCableCreate(SignalEditorTab *t, SignalEditorModulePort *p) {
		tab = t;
		port = p;
	}
	void on_update(const vec2 &m) override {
		tab->graph()->hover = tab->graph()->get_hover_data(m);
		target = nullptr;
		if (tab->graph()->hover.type == HoverData::Type::ModulePortIn or tab->graph()->hover.type == HoverData::Type::ModulePortOut) {
			auto pp = static_cast<SignalEditorModulePort*>(tab->graph()->hover.node);
			if ((pp->module != port->module) and (pp->is_out != port->is_out) and (pp->type == port->type))
				target = pp;
		}
		if (!target)
			tab->graph()->hover = HoverData();
	}
	void on_finish(const vec2 &m) override {
		if (target) {
			if (port->is_out)
				tab->chain->connect(port->module, port->index, target->module, target->index);
			else
				tab->chain->connect(target->module, target->index, port->module, port->index);
		}
	}
	void on_draw_post(Painter *p) override {
		p->set_color(theme.text);
		if (target) {
			p->set_line_width(5);
			p->draw_line(port->local_to_pixel(port->area.center()), target->local_to_pixel(target->area.center()));
			p->set_line_width(1);
		} else {
			p->draw_line(port->local_to_pixel(port->area.center()), get_event()->m);
		}
	}
};




SignalEditorModulePort::SignalEditorModulePort(SignalEditorTab *t, Module *m, int _index, SignalType _type, float dx, float dy, bool out) :
		scenegraph::NodeRel({dx - HOVER_RADIUS, dy - HOVER_RADIUS}, HOVER_RADIUS*2, HOVER_RADIUS*2) {
	align.dz = 10;
	set_perf_name("se:port");
	tab = t;
	module = m;
	index = _index;
	type = _type;
	is_out = out;
}

void SignalEditorModulePort::on_draw(Painter *p) {
	bool hovering = is_cur_hover();
	p->set_color(tab->signal_color(type, hovering));
	float r = hovering ? 7 : 5;
	p->draw_circle(area.center(), r);
}

bool SignalEditorModulePort::on_left_button_down(const vec2 &m) {
	if (is_out) {
		tab->chain->disconnect_out(module, index);
	} else {
		tab->chain->disconnect_in(module, index);
	}
	graph()->_mdp_prepare(new MouseDelayCableCreate(tab, this), m);
	return true;
}

string SignalEditorModulePort::get_tip() const {
	if (is_out)
		return _("output: ") + signal_type_name(type);
	else
		return _("input: ") + signal_type_name(type);
}

HoverData SignalEditorModulePort::get_hover_data(const vec2 &m) {
	auto h = HoverData();
	h.node = this;
	h.index = index;
	h.type = is_out ? HoverData::Type::ModulePortOut : HoverData::Type::ModulePortIn;
	return h;
}

}

