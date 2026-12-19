#include "voxel_graph_editor_plugin.h"
#include "../../constants/voxel_string_names.h"
#include "../../generators/graph/voxel_generator_graph.h"
#include "../../terrain/voxel_node.h"
#include "../../util/containers/container_funcs.h"
#include "../../util/godot/classes/button.h"
#include "../../util/godot/classes/editor_interface.h"
#include "../../util/godot/classes/editor_selection.h"
#include "../../util/godot/classes/node.h"
#include "../../util/godot/classes/object.h"
#include "../../util/godot/classes/resource_saver.h"
#include "../../util/godot/core/string.h"
#include "../../util/godot/editor_scale.h"
#include "../../util/string/format.h"
#include "editor_property_text_change_on_submit.h"
#include "voxel_graph_editor.h"
#include "voxel_graph_editor_inspector_plugin.h"
#include "voxel_graph_editor_io_dialog.h"
#include "voxel_graph_editor_window.h"
#include "voxel_graph_function_inspector_plugin.h"

#ifdef ZN_GODOT
#include "../../util/godot/core/callable_mp.h"
#include <editor/docks/editor_dock.h>
#endif

namespace zylann::voxel {

using namespace pg;
using namespace zylann::godot;

VoxelGraphEditorPlugin::VoxelGraphEditorPlugin() {}

// TODO GDX: Can't initialize EditorPlugins in their constructor when they access EditorNode.
// See https://github.com/godotengine/godot-cpp/issues/1179
void VoxelGraphEditorPlugin::init() {
	// EditorInterface *ed = get_editor_interface();
	_graph_editor = memnew(VoxelGraphEditor);
	_graph_editor->set_custom_minimum_size(Size2(0, 300) * EDSCALE);
	_graph_editor->connect(
			VoxelGraphEditor::SIGNAL_NODE_SELECTED,
			callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_node_selected)
	);
	_graph_editor->connect(
			VoxelGraphEditor::SIGNAL_NOTHING_SELECTED,
			callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_nothing_selected)
	);
	_graph_editor->connect(
			VoxelGraphEditor::SIGNAL_NODES_DELETED,
			callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_nodes_deleted)
	);
	_graph_editor->connect(
			VoxelGraphEditor::SIGNAL_REGENERATE_REQUESTED,
			callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_regenerate_requested)
	);
	_graph_editor->connect(
			VoxelGraphEditor::SIGNAL_POPOUT_REQUESTED,
			callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_popout_requested)
	);
	bottom_panel_add();

	// TODO Move this to `_enter_tree` and remove it on `_exit_tree`?
	Ref<VoxelGraphEditorInspectorPlugin> vge_inspector_plugin;
	vge_inspector_plugin.instantiate();
	add_inspector_plugin(vge_inspector_plugin);

	Ref<VoxelGraphFunctionInspectorPlugin> vgf_inspector_plugin;
	vgf_inspector_plugin.instantiate();
	vgf_inspector_plugin->set_listener(this);
	add_inspector_plugin(vgf_inspector_plugin);
}

bool VoxelGraphEditorPlugin::_zn_handles(const Object *p_object) const {
	if (p_object == nullptr) {
		return false;
	}
	// We have to handle both resources for now, because we automatically make the generator behave like a graph,
	// even though the graph is actually an internal property ("main function"). It saves clicks from the user.
	const VoxelGeneratorGraph *generator_ptr = Object::cast_to<VoxelGeneratorGraph>(p_object);
	if (generator_ptr != nullptr) {
		return true;
	}
	const VoxelGraphFunction *graph_ptr = Object::cast_to<VoxelGraphFunction>(p_object);
	if (graph_ptr != nullptr) {
		return true;
	}
	// In the past we would also handle `VoxelGraphNodeInspectorWrapper` for when we inspect nodes of the graph, but
	// Godot does not actually allow a plugin to handle multiple resources simultaneously. Instead, we do something
	// different.
	// See https://github.com/godotengine/godot/issues/73650
	return false;
}

void VoxelGraphEditorPlugin::_zn_edit(Object *p_object) {
	// Workaround for when we inspect nodes of the graph...
	if (p_object == nullptr && _ignore_edit_null) {
		ZN_PRINT_VERBOSE(format("{}: ignored edit(null)", ZN_CLASS_NAME_C(VoxelGraphEditorPlugin)));
		return;
	}

	Ref<VoxelGeneratorGraph> generator;
	Ref<VoxelGraphFunction> graph;
	{
		VoxelGeneratorGraph *generator_ptr = Object::cast_to<VoxelGeneratorGraph>(p_object);
		if (generator_ptr != nullptr) {
			generator.reference_ptr(generator_ptr);
		}
	}
	{
		VoxelGraphFunction *graph_ptr = Object::cast_to<VoxelGraphFunction>(p_object);
		if (graph_ptr != nullptr) {
			graph.reference_ptr(graph_ptr);
		}
	}
	{
		VoxelGraphNodeInspectorWrapper *wrapper_ptr = Object::cast_to<VoxelGraphNodeInspectorWrapper>(p_object);
		if (wrapper_ptr != nullptr) {
			generator = wrapper_ptr->get_generator();
			graph = wrapper_ptr->get_graph();
		}
	}

	_graph_editor->set_undo_redo(get_undo_redo()); // UndoRedo isn't available in constructor

	if (generator.is_valid()) {
		const VoxelStringNames &sn = VoxelStringNames::get_singleton();
		Callable callable = callable_mp(this, &VoxelGraphEditorPlugin::_on_generator_changed);
		if (!generator->is_connected(sn.changed, callable)) {
			generator->connect(sn.changed, callable);
		}
	}

	_graph_editor->set_generator(generator);
	if (generator.is_null()) {
		_graph_editor->set_graph(graph);
	}

	{
		VoxelNode *voxel_node = nullptr;
		if (generator.is_valid()) {
			Array selected_nodes = get_editor_interface()->get_selection()->get_selected_nodes();
			for (int i = 0; i < selected_nodes.size(); ++i) {
				Node *node = Object::cast_to<Node>(selected_nodes[i]);
				ERR_FAIL_COND(node == nullptr);
				VoxelNode *vn = Object::cast_to<VoxelNode>(node);
				if (vn != nullptr && vn->get_generator() == generator) {
					voxel_node = vn;
					break;
				}
			}
		}
		_voxel_node.set(voxel_node);
		// TODO Sometimes Godot doesn't give me the node anymore, it gets null, despite it still being selected in the
		//      scene tree. But LOL NO because I selected a resource somehow that throws it off I guess??
		//      This causes the in-scene preview gizmos (such as range analysis) to disappear for
		//      no reason, and it drives me crazy when debugging bugs that are already painful to investigate.
		//      It happens if you select a graph node, and then the graph's background (i.e editing the graph resource).
		//      The only way to get non-null is to manually select the terrain node again in the scene tree.
		//      So I workaround this by... never setting it to null. It absolutely sucks.
		//      It shouldnt have pointer safety problems since we use an ObjectWeakRef.
		if (voxel_node != nullptr) {
			_graph_editor->set_voxel_node(voxel_node);
		}
	}

	if (_graph_editor_window != nullptr) {
		update_graph_editor_window_title();
	}
}

void VoxelGraphEditorPlugin::_zn_make_visible(bool visible) {
	// Workaround for when we inspect nodes of the graph...
	if (_ignore_make_visible) {
		ZN_PRINT_VERBOSE(format("{}: ignored make_visible({})", ZN_CLASS_NAME_C(VoxelGraphEditorPlugin), visible));
		return;
	}

	if (_graph_editor_window != nullptr) {
		return;
	}

	if (visible) {
		bottom_panel_show();

	} else {
		_voxel_node.set(nullptr);
		_graph_editor->set_voxel_node(nullptr);

		const bool pinned = _graph_editor_window != nullptr || _graph_editor->is_pinned_hint();
		if (!pinned) {
			bottom_panel_hide();

			// TODO Awful hack to handle the nonsense happening in `_on_graph_editor_node_selected`
			if (!_deferred_visibility_scheduled) {
				_deferred_visibility_scheduled = true;
				call_deferred("_hide_deferred");
			}
		}
	}
}

void VoxelGraphEditorPlugin::_hide_deferred() {
	_deferred_visibility_scheduled = false;
	if (bottom_panel_is_shown()) {
		// Still visible actually? Don't hide then
		return;
	}
	// The point is when the plugin's UI closed (for real, not closed and re-opened simultaneously!),
	// it should cleanup its UI to not waste RAM (as it references stuff).
	_zn_edit(nullptr);

	bottom_panel_collapse();
}

void VoxelGraphEditorPlugin::_on_graph_editor_node_selected(uint32_t node_id) {
	// Nodes are not Godot objects so we have to create a proxy.
	// We have to make a new wrapper every time because it has to target the same node for a given time.
	Ref<VoxelGraphNodeInspectorWrapper> wrapper;
	wrapper.instantiate();
	wrapper->setup(node_id, _graph_editor);
	// Workaround the new behavior that Godot will call `edit(nullptr)` first when editing another object, even if that
	// object is also handled by the plugin, and even if `inspector_only` is `true`. `edit(nullptr)` would cause the UI
	// to be cleaned up when a GraphNode is emitting its `selected` signal, causing destruction of that GraphNode.
	_ignore_edit_null = true;
	_ignore_make_visible = true;
	// Note: it's neither explicit nor documented, but the reference will stay alive due to EditorHistory::_add_object.
	// Specifying `inspector_only=true` because that's what other plugins do when they can edit "sub-objects"
	get_editor_interface()->inspect_object(*wrapper, String(), true);
	_ignore_edit_null = false;
	_ignore_make_visible = false;
	_node_wrappers.push_back(wrapper);
	// TODO Absurd situation here...
	// Even though we pass `inspector_only=true`, `inspect_object()` gets to a point where Godot calls
	// `make_visible(false)` on ALL plugins for some reason... and also calls `edit(null)` on our plugin.
	// I don't understand what's the point of that parameter then... so we have to ignore these calls, which works for
	// now luckily, because they are not using `call_deferred`.
	// https://github.com/godotengine/godot/issues/40166
}

void VoxelGraphEditorPlugin::inspect_graph_or_generator(const VoxelGraphEditor &graph_editor) {
	Ref<VoxelGeneratorGraph> generator = graph_editor.get_generator();
	if (generator.is_valid()) {
		_ignore_edit_null = true;
		get_editor_interface()->inspect_object(*generator);
		_ignore_edit_null = false;
		return;
	}
	Ref<VoxelGraphFunction> graph = graph_editor.get_graph();
	if (graph.is_valid()) {
		_ignore_edit_null = true;
		get_editor_interface()->inspect_object(*graph);
		_ignore_edit_null = false;
		return;
	}
}

void VoxelGraphEditorPlugin::_on_graph_editor_nothing_selected() {
	// The inspector is unfortunately designed like a singleton, so when we select nodes to edit their properties, it
	// prevents from still having access to the graph resource itself, to save it for example. I'd like to embed
	// properties inside the nodes themselves, but it's a bit more work (and a waste of space), and Godot doesn't expose
	// EditorInspector which would have allowed having a secondary inspector in the graph editor. So for now I make it
	// so deselecting all nodes in the graph (like clicking in the background) selects the graph.
	inspect_graph_or_generator(*_graph_editor);
}

void VoxelGraphEditorPlugin::_on_graph_editor_nodes_deleted() {
	// When deleting nodes, the selected one can be in them, but the inspector wrapper will still point at it.
	// Clean it up and inspect the graph itself.
	inspect_graph_or_generator(*_graph_editor);
}

template <typename F>
void for_each_node(Node *parent, F action) {
	action(parent);
	for (int i = 0; i < parent->get_child_count(); ++i) {
		for_each_node(parent->get_child(i), action);
	}
}

void VoxelGraphEditorPlugin::_on_graph_editor_regenerate_requested() {
	// We could be editing the graph standalone with no terrain loaded
	VoxelNode *terrain_node = _voxel_node.get();
	if (terrain_node != nullptr) {
		// Re-generate the selected terrain.
		terrain_node->restart_stream();

	} else {
		// The node is not selected, but it might be in the tree
		Node *root = get_editor_interface()->get_edited_scene_root();

		if (root != nullptr) {
			Ref<VoxelGeneratorGraph> generator = _graph_editor->get_generator();
			ERR_FAIL_COND(generator.is_null());

			for_each_node(root, [&generator](Node *node) {
				VoxelNode *vnode = Object::cast_to<VoxelNode>(node);
				if (vnode != nullptr && vnode->get_generator() == generator) {
					vnode->restart_stream();
				}
			});
		}
	}
}

void VoxelGraphEditorPlugin::_on_graph_editor_popout_requested() {
	undock_graph_editor();
}

void VoxelGraphEditorPlugin::_on_graph_editor_window_close_requested() {
	dock_graph_editor();
}

void VoxelGraphEditorPlugin::_on_generator_changed() {
	// This is to workaround the fact Godot won't save resource A if we edit a built-in resource B inside it from a
	// custom editor with UndoRedoManager.
	//
	// So far from my experience, Godot's main way of detecting if a resource has changed is by having it
	// appear in UndoRedo actions. But if a resource is built-in (embedded in another), it will not be saved with Ctrl+S
	// unless the resource that contains it is saved. Sadly, Godot devs I discussed with so far seem to be unaware of
	// how this situation is supposed to be handled with custom editors. As if it was an edge case that was somehow
	// luckily avoided in the engine, or dealt with using ad-hoc per-case hacks.
	// There is `Object::set_edited` and `Resource::owners`, which are used in arbitrary places of the editor, but of
	// course not exposed to scripts or extensions and no idea how they work with nesting...
	// Maybe I haven't yet encountered The Dev Who Knows...
	//
	// This workaround might not even be enough if the edited graph is nested deeper. Pushing to the extreme, we would
	// have to trace back containing resources recursively until we find the one with a file path, and tell Godot that
	// it needs to be marked for saving, but that's just incredibly tedious to do, as resources don't just have "parent"
	// properties like nodes do...
	//
	// See https://github.com/godotengine/godot-proposals/discussions/7168
	Ref<VoxelGeneratorGraph> generator = _graph_editor->get_generator();
	if (generator.is_valid()) {
		set_object_edited(**generator);
	}
}

void VoxelGraphEditorPlugin::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		init();

	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		for (Ref<VoxelGraphNodeInspectorWrapper> &w : _node_wrappers) {
			ERR_CONTINUE(w.is_null());
			w->detach_from_graph_editor();
		}
	}
}

void VoxelGraphEditorPlugin::undock_graph_editor() {
	ERR_FAIL_COND(_graph_editor_window != nullptr);
	ZN_PRINT_VERBOSE("Undock voxel graph editor");

	bottom_panel_remove();

	_graph_editor->set_popout_button_enabled(false);
	_graph_editor->set_anchors_preset(Control::PRESET_FULL_RECT);
	// I don't know what hides it but I needed to make it visible again
	_graph_editor->show();

	_graph_editor_window = memnew(VoxelGraphEditorWindow);
	update_graph_editor_window_title();
	_graph_editor_window->add_child(_graph_editor);
	_graph_editor_window->connect(
			"close_requested", callable_mp(this, &VoxelGraphEditorPlugin::_on_graph_editor_window_close_requested)
	);

	Node *base_control = get_editor_interface()->get_base_control();
	base_control->add_child(_graph_editor_window);

	_graph_editor_window->popup_centered_ratio(0.6);
}

void VoxelGraphEditorPlugin::dock_graph_editor() {
	ERR_FAIL_COND(_graph_editor_window == nullptr);
	ZN_PRINT_VERBOSE("Dock voxel graph editor");

	_graph_editor->get_parent()->remove_child(_graph_editor);
	_graph_editor_window->queue_free();
	_graph_editor_window = nullptr;

	_graph_editor->set_popout_button_enabled(true);

	bottom_panel_add();
	bottom_panel_show();
}

#ifdef ZN_GODOT

void VoxelGraphEditorPlugin::bottom_panel_add() {
	if (_dock == nullptr) {
		_dock = memnew(EditorDock);
		_dock->set_title(ZN_TTR("Voxel Graph"));
		_dock->set_layout_key("VoxelGraph");
		_dock->set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
		// The graph editor has its own pop-out window.
		_dock->set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL);
		// Only shown while a graph is being edited.
		_dock->set_global(false);
		_dock->set_transient(true);
		add_dock(_dock);
		_dock->close();
	}
	_dock->add_child(_graph_editor);
	_dock_shown = false;
}

void VoxelGraphEditorPlugin::bottom_panel_remove() {
	ERR_FAIL_COND(_dock == nullptr);
	_dock->close();
	_dock->remove_child(_graph_editor);
	_dock_shown = false;
}

void VoxelGraphEditorPlugin::bottom_panel_show() {
	ERR_FAIL_COND(_dock == nullptr);
	_dock_shown = true;
	_dock->make_visible();
}

void VoxelGraphEditorPlugin::bottom_panel_hide() {
	// Closing is deferred to `bottom_panel_collapse`, because the editor often hides then re-shows the plugin
	// immediately.
	_dock_shown = false;
}

bool VoxelGraphEditorPlugin::bottom_panel_is_shown() const {
	return _dock_shown;
}

void VoxelGraphEditorPlugin::bottom_panel_collapse() {
	ERR_FAIL_COND(_dock == nullptr);
	_dock->close();
}

#else

void VoxelGraphEditorPlugin::bottom_panel_add() {
	_bottom_panel_button = add_control_to_bottom_panel(_graph_editor, ZN_TTR("Voxel Graph"));
	_bottom_panel_button->hide();
}

void VoxelGraphEditorPlugin::bottom_panel_remove() {
	remove_control_from_bottom_panel(_graph_editor);
	_bottom_panel_button = nullptr;
}

void VoxelGraphEditorPlugin::bottom_panel_show() {
	_bottom_panel_button->show();
	make_bottom_panel_item_visible(_graph_editor);
}

void VoxelGraphEditorPlugin::bottom_panel_hide() {
	_bottom_panel_button->hide();
}

bool VoxelGraphEditorPlugin::bottom_panel_is_shown() const {
	return _bottom_panel_button->is_visible();
}

void VoxelGraphEditorPlugin::bottom_panel_collapse() {
	if (_graph_editor->is_visible_in_tree()) {
		hide_bottom_panel();
	}
}

#endif

void VoxelGraphEditorPlugin::update_graph_editor_window_title() {
	ERR_FAIL_COND(_graph_editor_window == nullptr);

	String res_path;
	String type_name;

	if (_graph_editor->get_generator().is_valid()) {
		res_path = _graph_editor->get_generator()->get_path();
		type_name = VoxelGeneratorGraph::get_class_static();

	} else if (_graph_editor->get_graph().is_valid()) {
		res_path = _graph_editor->get_graph()->get_path();
		type_name = VoxelGraphFunction::get_class_static();
	}

	String title;
	if (!res_path.is_empty()) {
		title = res_path;
		title += " - ";
		title += type_name;
	} else {
		title = "VoxelGraphEditor (no graph opened)";
	}

	_graph_editor_window->set_title(title);
}

void VoxelGraphEditorPlugin::edit_ios(Ref<VoxelGraphFunction> graph) {
	if (_io_dialog == nullptr) {
		_io_dialog = memnew(VoxelGraphEditorIODialog);
		_io_dialog->set_undo_redo(get_undo_redo());
		Control *base_control = get_editor_interface()->get_base_control();
		base_control->add_child(_io_dialog);
	}

	_io_dialog->set_graph(graph);
	_io_dialog->popup_centered();
}

void VoxelGraphEditorPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_hide_deferred"), &VoxelGraphEditorPlugin::_hide_deferred);
}

} // namespace zylann::voxel
