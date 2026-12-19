#include "editor_property_aabb_min_max.h"
#include "../../util/godot/classes/control.h"
#include "../../util/godot/classes/grid_container.h"
#include "../../util/godot/classes/label.h"
#include "../../util/godot/classes/node.h"

#ifdef ZN_GODOT
#include "../../util/godot/core/callable_mp.h"
#endif

namespace zylann {

ZN_EditorPropertyAABBMinMax::ZN_EditorPropertyAABBMinMax() {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(4);
	add_child(grid);

	for (unsigned int i = 0; i < _spinboxes.size(); i++) {
		if (i == 0) {
			Label *min_label = memnew(Label);
			min_label->set_text("Min");
			grid->add_child(min_label);

		} else if (i == 3) {
			Label *max_label = memnew(Label);
			max_label->set_text("Max");
			grid->add_child(max_label);
		}

		EditorSpinSlider *sb = memnew(EditorSpinSlider);
		sb->set_flat(true);
		sb->set_h_size_flags(SIZE_EXPAND_FILL);
		sb->connect("value_changed", callable_mp(this, &ZN_EditorPropertyAABBMinMax::_on_value_changed));
		_spinboxes[i] = sb;

		add_focusable(sb);

		grid->add_child(sb);
	}

	_spinboxes[0]->set_label("X");
	_spinboxes[1]->set_label("Y");
	_spinboxes[2]->set_label("Z");
	_spinboxes[3]->set_label("X");
	_spinboxes[4]->set_label("Y");
	_spinboxes[5]->set_label("Z");

	set_bottom_editor(grid);
}

void ZN_EditorPropertyAABBMinMax::_zn_set_read_only(bool p_read_only) {
	for (unsigned int i = 0; i < _spinboxes.size(); i++) {
		_spinboxes[i]->set_read_only(p_read_only);
	}
};

void ZN_EditorPropertyAABBMinMax::_on_value_changed(double val) {
	if (_ignore_value_change) {
		return;
	}

	AABB p;
	p.position.x = _spinboxes[0]->get_value();
	p.position.y = _spinboxes[1]->get_value();
	p.position.z = _spinboxes[2]->get_value();
	p.size.x = _spinboxes[3]->get_value() - p.position.x;
	p.size.y = _spinboxes[4]->get_value() - p.position.y;
	p.size.z = _spinboxes[5]->get_value() - p.position.z;

	emit_changed(get_edited_property(), p, "");
}

void ZN_EditorPropertyAABBMinMax::_zn_update_property() {
	const AABB val = get_edited_object()->get(get_edited_property());

	_ignore_value_change = true;

	_spinboxes[0]->set_value(val.position.x);
	_spinboxes[1]->set_value(val.position.y);
	_spinboxes[2]->set_value(val.position.z);
	_spinboxes[3]->set_value(val.position.x + val.size.x);
	_spinboxes[4]->set_value(val.position.y + val.size.y);
	_spinboxes[5]->set_value(val.position.z + val.size.z);

	_ignore_value_change = false;
}

void ZN_EditorPropertyAABBMinMax::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_THEME_CHANGED: {
			Span<const Color> colors = editor_property_get_colors(*this);
			for (unsigned int i = 0; i < _spinboxes.size(); i++) {
				_spinboxes[i]->add_theme_color_override("label_color", colors[i % 3]);
			}
		} break;
	}
}

void ZN_EditorPropertyAABBMinMax::setup(
		double p_min,
		double p_max,
		double p_step,
		bool p_no_slider,
		const String &p_suffix
) {
	for (unsigned int i = 0; i < _spinboxes.size(); i++) {
		_spinboxes[i]->set_min(p_min);
		_spinboxes[i]->set_max(p_max);
		_spinboxes[i]->set_step(p_step);
#if defined(ZN_GODOT)
		// `set_hide_slider` is deprecated since Godot 4.6
		_spinboxes[i]->set_control_state(
				p_no_slider ? EditorSpinSlider::CONTROL_STATE_HIDE : EditorSpinSlider::CONTROL_STATE_DEFAULT
		);
#else
		_spinboxes[i]->set_hide_slider(p_no_slider);
#endif
		_spinboxes[i]->set_allow_greater(true);
		_spinboxes[i]->set_allow_lesser(true);
		_spinboxes[i]->set_suffix(p_suffix);
	}
}

void ZN_EditorPropertyAABBMinMax::_bind_methods() {}

} // namespace zylann
