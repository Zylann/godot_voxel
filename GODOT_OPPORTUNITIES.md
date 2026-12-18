# Voxel Tools: Godot 4.4–4.8 features the code base could use

**Subject.** godot_voxel `master` at 5c13111d (2026-12-11), the same commit as `CODE_AUDIT.md`.
**Compared against.** Godot `4.3-stable` through `4.8-stable` (tagged 2026-12-10), and Godot `master` at a7f39f70 (4.9-dev, 2026-12-17).
**godot-cpp.** The commit the extension CI pins, b4ce22a7.

Nothing in this report was built or run. Each claim cites the file and line it rests on, in either repository. A claim that needs a prototype says so.

## How this was done

- **Doc diff.** I parsed the class reference XML at every tag from 4.3 to master. For the 183 classes the voxel code names, I listed every member added, deprecated or removed, with the first tag that has it. The diff starts at 4.3. Gaps older than that are taken from the code's own `TODO GDX` and workaround comments.
- **Wait-list.** There are 165 such comments, 48 of them `TODO GDX`. The 46 distinct Godot, godot-cpp and proposal issues they cite were checked for their current state.
- **GDExtension interface.** I diffed the function list across versions: 163 in 4.3, 179 in 4.7 and 4.8.
- **Version guards.** I counted every `GODOT_VERSION_MINOR` conditional and worked out which become dead at each possible minimum version.
- **Verification.** Every removal the diff reported was checked against the voxel code. Those the voxel code calls, and the deprecations it calls, were then checked in the C++ source of the tag.

The guard-by-guard list is in the appendix.

---

## 0. What a newer API costs: two floors, one per build

Every item below carries a cost, and the cost differs between the two ways the code is built.

### Module builds: the floor is Godot 4.0

`linux.yml` builds the editor against the `4.0`, `4.1`, `4.2`, `4.3`, `4.4`, `4.5` and `4.6` branches, `4.7.2-stable` and `master`. Every job passed at 5c13111d (Actions run 48803057190).

So none of the 62 simple version guards is dead code today. Using any API newer than 4.0 in a module build means adding an `#if` and keeping the old path beside it.

This table shows how many of those 62 guards each possible floor would make dead:

| Module floor | 4.1 | 4.2 | 4.3 | 4.4 | 4.5 | 4.6 | 4.7 | 4.8 |
|---|---|---|---|---|---|---|---|---|
| Dead guards | 0 | 12 | 25 | 42 | 50 | 57 | 60 | 62 |

The appendix lists each guard with the floor that makes it dead. One more guard, in `util/godot/core/version.h:16`, is a compound condition and is not counted.

### GDExtension builds: the floor is 4.5 or 4.6, and either way the manifest says 4.4.1

The version an extension build targets is set in two places that don't obviously agree. A third place, the manifest, states a lower minimum than either.

1. **`SConstruct:72`** asks for 4.5: `SConscript(godot_cpp_path + "/SConstruct", {"api_version": "4.5"})`. No workflow passes `api_version=` on the command line (`extension_builds.yml:132`).
2. **godot-cpp reads it this way:**
   - Its `SConstruct` imports only `env` and `customs` (lines 11–25 at b4ce22a). Its `api_version` option defaults to `env.get("api_version", None)` (`tools/godotcpp.py:267-272`).
   - Read literally, the exported value never reaches it. Then the pinned CI build would fall back to the default `extension_api.json`, whose header says `version_minor: 6`. `GODOT_VERSION_MINOR` is generated from that header (`binding_generator.py:2330-2331`).
   - **But** releases use godot-cpp `master` (`extension_release.yml:21`). There, `api_version` has been mandatory since before the last release ("'api_version' must be provided", `tools/godotcpp.py:562-565`; it was already in the parent of 6b647d58e, 2026-08-31).
   - The 2026-08-20 release run (32419292967) built every platform successfully. So the value does reach godot-cpp by a route I couldn't trace, and the intended 4.5 is the likelier reading.
3. **`project/addons/zylann.voxel/voxel.gdextension:4`** declares `compatibility_minimum = "4.4.1"`. That is below both readings, so Godot 4.4 will try to load a binary built for the 4.5 or 4.6 API.

**Fix.** Set `compatibility_minimum` to the `api_version` actually built. Pass `api_version` explicitly (on the command line, or by exporting `env`) so the build doesn't depend on behaviour that is hard to follow.

**Consequence.** Every API added in 4.4 or 4.5 is free to use in extension builds today; 4.6 APIs probably need one guard. Three guards in GDExtension-only branches are dead under either reading:
- `util/godot/classes/editor_import_plugin.cpp:188`
- `util/godot/classes/editor_import_plugin.h:142`
- `util/godot/classes/graph_edit.cpp:52`

### Policy note

`doc/source/development.md:326` asks to "keep Godot usage to a minimum" and to prefer the `util/` equivalents. Most items below are not that kind of change: they answer a workaround or TODO the code already carries. Where an item would replace custom code with a Godot class, it says so and ranks lower.

---

## 1. Compatibility with 4.8

### 1.1 Module build: almost certainly compiles, but not tested as such

- Godot `master` was bumped to 4.9-dev at 2026-12-10 16:11, after the 4.8-stable bump.
- The `master Editor` job in the 5c13111d run passed. That run started at 2026-12-11 14:30 UTC, after both bumps.
- The 4.8 release itself is not in any matrix. The release artifacts are built from `4.7.2-stable` in `linux.yml:112-135`, and from the same tag in the Windows and macOS workflows.

**Suggestion:** add `4.8-stable` to the matrix and decide which version the artifacts track.

### 1.2 GDExtension build: never built against the 4.8 API

- The CI pin supports API versions 4.3 to 4.7 only (`tools/godotcpp.py:179`).
- godot-cpp `master`, which releases build with, added 4.8 in 562110274 (2026-10-16). But the build asks for a fixed older API (§0), so neither path targets 4.8.
- A binary built for an older API is meant to load in a newer engine, so it should load in 4.8. Nothing exercises that.

### 1.3 At least three calls are compiled out when Godot is built with `deprecated=no` (since 4.6)

These were found through the doc diff. A deprecation that exists only in C++ wouldn't show up there, so there may be more.

| Voxel call site | Declaration in Godot | Replacement |
|---|---|---|
| `editor/graph/voxel_graph_editor_plugin.cpp:59`, `:388` (`add_control_to_bottom_panel`) and `:357` (`remove_control_from_bottom_panel`) | `editor/plugins/editor_plugin.h:159-160` (4.8) and `:155` (4.6), inside `#ifndef DISABLE_DEPRECATED` | `EditorPlugin::add_dock` / `remove_dock` with an `EditorDock` whose `default_slot` is `DOCK_SLOT_BOTTOM` (4.6). `EditorDock` is still marked experimental in 4.6, 4.7.2 and 4.8. |
| `editor/terrain/editor_property_aabb_min_max.cpp:111` (`set_hide_slider`) | `editor/gui/editor_spin_slider.h:146` (4.8) and `:126` (4.6), inside `#ifndef DISABLE_DEPRECATED` | `EditorSpinSlider::set_control_state` (4.6) |

**Who this affects.** A module build fails to compile against an engine configured with `deprecated=no`, which is the usual setting for size-optimised custom builds.

Whether extension builds have the same problem was not checked. The deprecation guards I found in godot-cpp's generator wrap interface functions, not class methods.

**Cost.** Add a `#if GODOT_VERSION_MINOR >= 6` path. The dock replacement is the larger of the two, and it depends on an experimental class.

### 1.4 One deprecated call that still compiles

`generators/graph/voxel_graph_function.cpp:620` calls `String::is_valid_identifier()`, deprecated in 4.4.

In 4.8 it is still compiled, and it forwards to `is_valid_ascii_identifier()` (`core/string/ustring.h:672`). Switch when convenient.

### 1.5 A comment names the wrong version

`util/godot/classes/physics_server_3d.h:12` says the `PhysicsServer3D` enums moved "Starting from Godot 4.7". They moved in 4.8:
- `servers/physics_3d/physics_server_3d_enums.h` first appears in `4.8-stable`, not `4.7.2-stable`.
- godot#120983 has milestone 4.8.

The guard (`<= 7`) is correct; only the comment is wrong.

### 1.6 The headless workaround is correctly guarded and needs nothing

- `engine/voxel_engine.cpp:116-127` turns off threaded resource building under a headless `DisplayServer`, inside `#if ... MINOR <= 7`.
- The Godot fix is godot#121958: the dummy renderer's `RID_Owner`s become thread-safe. In `servers/rendering/dummy/storage/mesh_storage.h:50`, `RID_Owner<DummyMesh, true>` is present in `4.8-stable` but not in `4.7.2-stable`, despite the PR's `cherrypick:4.7` label.
- So the guard is right. It can be deleted when the floor reaches 4.8.

### 1.7 No removal breaks the voxel code

The doc diff reported a few removals. Most are artefacts of how the reference is written:

- The `AcceptDialog` and `ConfirmationDialog` `title` rows are property overrides moving.
- `ImageTexture.get_format` (4.7) moved to `Texture2D`. `Node.get_rpc_config` (4.5) was renamed. The voxel code calls neither.

Two of the "removed" members are called by the voxel code, and both still resolve:

- **`EditorFileDialog.add_filter`** (`editor/graph/voxel_graph_node_dialog.cpp:171-172`). The method drops off `EditorFileDialog`'s own page at 4.6 because the class was rebased onto `FileDialog`. It derives from `FileDialog` at 4.8-stable (`editor/gui/editor_file_dialog.h:37`) and from `ConfirmationDialog` at 4.5-stable. `FileDialog::add_filter` is at `scene/gui/file_dialog.h:416`.
- **`GraphEdit.get_connection_list`** (`util/godot/classes/graph_edit.cpp:49`, extension build). In 4.4 it became the getter of the `connections` property (`GraphEdit.xml:350` at 4.8).

The one real removal the code touches, `RenderingServer::instance_set_interpolated` (removed in 4.5), is already guarded by `== 4` (`util/godot/direct_mesh_instance.cpp:125`, `util/godot/direct_multimesh_instance.cpp:117`).

The GDExtension interface gains no functions in 4.8.

---

## 2. New in 4.8

4.8 adds 34 classes and a modest number of members to the classes the voxel code uses. Almost none of it applies.

| 4.8 addition | Applies? | Why |
|---|---|---|
| `FuzzySearch` (experimental) | Weakly | `editor/graph/voxel_graph_node_dialog.cpp:291` filters the add-node menu with `item.name.findn(filter)`, a plain substring match. `FuzzySearch.search_all` would rank matches and tolerate typos. It is an editor nicety on an experimental class, and the kind of change the policy note ranks low. |
| `RenderingServer.mesh_surface_get_{vertex,attribute,index,skin}_buffer_rd_rid` | No, as things stand | These would let compute write straight into a mesh's GPU buffers. But the module's compute runs on its own local `RenderingDevice` (`engine/gpu/compute_shader_resource.h:13-16`), and these RIDs come from the main device. I didn't confirm whether one device can use another's buffer RIDs, but each device keeps its own RID owners, so most likely not. Using them would then mean moving GPU work to the main device, which the module avoids on purpose. |
| `Physics*Result3D` (6 classes, plus their 2D twins) | No | The module makes no physics-space queries. |
| `LineBase3D`, `Trail3D` | No | They are nodes. `util/godot/debug_renderer.h` draws through a node-less `DirectMultiMeshInstance`. |
| `TextureStreaming`, `StreamedTexture2D` (experimental) | No | They stream imported textures. The detail textures are generated at run time. |
| `Shader.set_include_path`, `ResourceLoader.get_resource_type`, `ClassDB.is_class_exposed`, `EditorInterface.is_exiting` | No current use | No call site needs them. |
| Animation, XR, visual-shader groups, `ScenePaint2DEditor` | No | Not used by the module. |

The gains are in sections 3 and 4.

---

## 3. 4.4–4.7 features that answer the code's own TODOs

These come first because the code already asks for them, so they don't conflict with the policy. Each row gives the first Godot tag that has the feature, and its cost in each build.

### 3.1 Main-loop callbacks in place of `VoxelEngineUpdater` (GDExtension, 4.5)

**What the API offers.** `register_main_loop_callbacks` (GDExtension interface, `@since 4.5`) takes `startup_func`, `frame_func` and `shutdown_func`. godot-cpp at the pin wraps them as `register_startup_callback`, `register_frame_callback` and `register_shutdown_callback` (`include/godot_cpp/godot.hpp:117-124`, under `GODOT_VERSION_MINOR >= 5`).

**What it would replace.** Today, `VoxelEngineUpdater` is a hidden node, `"VoxelEngineUpdater_dont_touch_this"`, that terrain nodes add to the scene root on first use. Its `NOTIFICATION_PROCESS` calls `VoxelEngine::process()`, which carries the comment "To workaround the absence of API to have a custom server processing in the main loop" (`engine/voxel_engine_updater.cpp:48-53`).

In extension builds, the callbacks would remove:
- the exposed helper class, `register_types.cpp:381`, with its "I don't want to expose these classes" TODO;
- the node leak when `add_child` fails (`voxel_engine_updater.cpp:41-43`);
- the lazy `try_initialize_gpu_features()` call (`:45`), which works around godot-cpp#1180 and is also referred to from `engine/voxel_engine.h:167`. `startup_func` runs once Godot is fully initialised.
- `register_types.cpp:394`, "Not possible to access the default `RenderingDevice` to query its limits". This can probably be done in `startup_func` too; unverified.

**Costs, all verified.**

1. **Module builds get no equivalent.** Godot calls these callbacks only through `GDExtensionManager` (`main/main.cpp:4904, 5154, 5289` at 4.8-stable), so module builds keep the node. The result is two code paths, not one.
2. **Results reach the screen a frame later.** `GDExtensionManager::frame()` runs after `RenderingServer::draw()` (`main/main.cpp:5153-5154`, just after the draw block at `:5125-5146`). The node's `NOTIFICATION_PROCESS` runs before the draw.

   Mesh results are applied directly inside `VoxelEngine::process()`. The task's `apply_result()` (`engine/voxel_engine.cpp:352`) calls the terrain's `mesh_output_callback`, which queues an `ApplyMeshUpdateTask` on the time-spread runner, and that runner is drained in the same `process()` call (`:358`). Detail textures are applied straight from their callback (`terrain/variable_lod/voxel_lod_terrain.cpp:170-173`).

   The terrain's own comment says this callback design exists "because this kind of task scheduling would otherwise delay the update by 1 frame" (`voxel_lod_terrain.cpp:143-145`). Moving `process()` into `frame_func` would bring back exactly that frame. godot-cpp's comment describes `frame_func` only as "after all `_process()` methods … and before `ScriptServer::frame()`", which hides this.
3. **Pause behaviour matches.** `frame_func` runs whether or not the tree is paused, as the node does through `PROCESS_MODE_ALWAYS` (`voxel_engine_updater.cpp:17`).

**Verdict.** Use `startup_func` for the initialisation items, which carry no latency cost. Keep the per-frame tick where it is, or split it: tick from `frame_func`, but apply results from a node or a `SceneTree::process_frame` connection that runs before the draw. That split needs a prototype.

### 3.2 Smaller editor items for extension builds

| Voxel site | TODO today | Godot API, first tag | Cost |
|---|---|---|---|
| `editor/graph/voxel_graph_node_dialog.cpp:227` (the extension build has no "Quick Open Custom Function…" entry); the module path is `:394-406` | "EditorQuickOpen is not exposed to extensions" | `EditorInterface.popup_quick_open(callback, base_types)`, 4.4 | Free for extensions. The module already takes a `>= 4` path through the internal `EditorNode::get_quick_open_dialog()` (`:401`, plus the `editor/editor_node.h` include at `:27-29`). Switching that path to the public API removes an internal include. |
| `editor/blocky_library/voxel_blocky_model_editor_inspector_plugin.h:14`, `editor/blocky_library/voxel_blocky_model_viewer.h:22` | "`EditorUndoRedoManager` isn't a singleton yet in GDExtension, so it has to be injected" | `EditorInterface.get_editor_undo_redo()`, 4.4 | Free for extensions; one `#if` for modules. Removes the `set_undo_redo` plumbing. |
| `util/godot/classes/object.cpp:72-90` | "Object::set_edited is not exposed": a throwaway `UndoRedo` action is created so the editor marks the resource edited | `EditorInterface.set_object_edited(object, true)`, 4.6 | One guard for extensions if they build against 4.5 (§0); one `#if` for modules. Removes the trick. |

### 3.3 godot-cpp has already closed these; only the TODO comments remain

None of these depends on the Godot version; each is in godot-cpp at the pinned commit.

- **`register_types.cpp:378-382`**: "no way not to expose" `ZN_GodotThreadHelper` and `VoxelEngineUpdater`. `GDREGISTER_INTERNAL_CLASS` / `register_internal_class` exist (`include/godot_cpp/core/class_db.hpp:160, 325, 392`).
- **`meshers/blocky/types/voxel_blocky_type.cpp:902`**: "Variant has no operator to convert to 8-bit integers". `Variant::operator int8_t` / `uint8_t` / `int16_t` exist (`include/godot_cpp/variant/variant.hpp:223-228`).
- **`meshers/blocky/voxel_mesher_blocky.cpp:10`**: "String has no `operator+=`". The generator emits five overloads (`binding_generator.py:989-993`).
- **`editor/graph/voxel_graph_editor.h:119`**: "TypedArray isn't available". The generator emits `TypedArray<…>` and its header (`binding_generator.py:741-742, 2941-2966`). The neighbouring "Can't bind methods taking a child class of `Object*`" (`:121`) was not checked.
- **`storage/voxel_buffer_gd.cpp:699-705`**: "GodotCpp is missing the implementation of `Callable::call`". This one is a bug: `for_each_voxel_metadata` never calls the callback in extension builds, while `:730` in the same file calls `callback.call(...)` fine. It is already `CODE_AUDIT.md` line 1058.

### 3.4 Remove a GPU round trip from each compute batch (4.4; needs a prototype)

**The TODOs.** `engine/gpu/compute_shader_resource.h:13-16` says "Godot doesn't have APIs to asynchronously upload/download data", and `engine/gpu/gpu_task_runner.cpp:95` that "Godot's API being synchronous".

**What happens today.** The runner calls `submit()`, then `sync()`, then `buffer_get_data()` (`gpu_task_runner.cpp:170-188`). On its own, `buffer_get_data` records a copy and then calls `_flush_and_stall_for_all_frames()` (`servers/rendering/rendering_device.cpp:1356-1401`, at 4.8-stable). So every batch waits on the GPU twice.

**What 4.4 offers.** `buffer_get_data_async` and `texture_get_data_async`. On a local device:
- `frame_count` is 1 (`rendering_device.cpp:8631-8634`).
- `sync()` calls `_begin_frame()`, which calls `_stall_for_frame()` (`:8157-8163`, `:8305-8308`).
- `_stall_for_frame()` is where pending download callbacks are flushed (`:8479-` onward).

So a download requested before `submit()` should arrive inside the existing `sync()`, with no second stall. `engine/detail_rendering/render_detail_texture_gpu_task.cpp:571` (`texture_get_data`) follows the same pattern.

**Limits.**
- This doesn't make the API non-blocking. The dedicated GPU thread stays.
- It needs a prototype: I read the code, I didn't run it.

**Cost.** One `#if >= 4` in module builds; free in extension builds.

### 3.5 Profiling zones for every profiler Godot supports (4.6, module builds)

Godot 4.6's `core/profiling/profiling.h` supports Tracy, Perfetto and Apple Instruments (`GODOT_USE_TRACY`, `GODOT_USE_PERFETTO`, `GODOT_USE_INSTRUMENTS`). It defines `GodotProfileZone(name)` and `GodotProfileFrameMark` for each.

`util/profiling.h:7-30` already includes that header on 4.6+, but maps its macros only when `TRACY_ENABLE` is set. Mapping `ZN_PROFILE_SCOPE_NAMED` to `GodotProfileZone` on 4.6+ would make the voxel zones show up in whichever profiler the engine was built with.

**Caveats.**
- `ZN_PROFILE_SCOPE()` has no name, so it would need `__func__`.
- The plot, message and thread-name macros have no counterpart outside Tracy.

### 3.6 Lower-value 4.4–4.7 items

- **`EditorImportPlugin::_get_format_version` (4.4).** The voxel importers don't implement it. Bumping it would make Godot reimport assets after the importer's output format changes. Free for extensions.
- **`Thread::is_main_thread()` as a static (4.6).** Exposed to extensions. Worth checking against any main-thread detection the extension build does by hand; I found no TODO asking for it.
- **Typed `Dictionary` (4.4) in bound methods.** Better editor hints and docs for methods that return dictionaries. Cosmetic.

### 3.7 Workarounds for Godot bugs that are now fixed

Each was cited in the code and has since been closed as completed. The version is the issue's milestone, which usually but not always matches the first release with the fix.

| Voxel site | Issue | Milestone | Removable under the module floor (4.0)? |
|---|---|---|---|
| `util/godot/classes/shader.cpp:9-10` (`shader_has_uniform` walks the parameter list instead of calling `Shader.has_uniform()`) | godot#64467 | 4.0 | Yes, today, once confirmed in a 4.0 build |
| `generators/graph/voxel_graph_function.h:346-348` (`_b_set_node_param_null`, because UndoRedo couldn't pass a trailing `null`) | godot#36895 | 4.0 | Yes, today. It is bound to scripts, so removing it changes the API; deprecate it first |
| `meshers/blocky/voxel_mesher_blocky.h:79-80`, `meshers/cubes/voxel_mesher_cubes.h:80` (`std::vector` chosen because Godot's `Vector` "does not yield" capacity benefits) | godot#24731 | 4.0 | The stated reason is gone. Whether `std::vector` is still faster is a separate question, and the policy note favours keeping it |
| `editor/graph/voxel_graph_editor_plugin.cpp:88-91` (multi-resource handling avoided) | godot#73650 | 4.2 | At a 4.2 floor |
| `editor/instance_library/voxel_instance_library_multimesh_item_inspector_plugin.cpp:74-79` (`parse_property` reaching every plugin) | godot#71236 | 4.3 | At a 4.3 floor; the null check itself is harmless to keep |
| `engine/detail_rendering/render_detail_texture_gpu_task.cpp:576-582` (uniform sets freed by hand before Godot auto-frees them) | godot#103073 | 4.6 | Possibly at 4.6. The comment also covers resource re-use, which the fix may not, so check before removing |

### What the remaining wait-list items need

**Checked against master's reference, still unanswered:**
- `Shape3D` has no debug colour (no `debug_color` in `Shape3D.xml`; godot#100328 is still an open PR). `SceneTree.get_debug_collisions_color` is still not exposed (`util/godot/classes/shape_3d.cpp:15`, `shape_3d.h:27`).
- `Resource` still has no overridable `_duplicate` virtual, only `duplicate` and `duplicate_deep` (4.5) (`meshers/blocky/voxel_mesher_blocky.h:60-62`, `meshers/cubes/voxel_mesher_cubes.h:54`).
- `RenderingDevice` still has no async compute (`engine/gpu/gpu_task_runner.cpp:104`). That is a different thing from the async readback in §3.4.

**Partly answered:** `util/godot/shader_material_pool.cpp:66` gives two reasons for not using `Shader::get_param_list`: it isn't exposed, and it prepends `shader_params/`. `Shader.get_shader_uniform_list` has been exposed throughout (it is in `Shader.xml` at 4.3 and master), so only the second reason may still hold.

**Not checked:** these are godot-cpp binding limits, or members the reference wouldn't show:
- binding methods that take `Node*` or `SceneTree*`, or return `godot::Error`;
- `Control::gui_input()` and `_get_property_colors`;
- configuration warnings on resources;
- `StringName::operator==(const char*)`;
- the "Can't bind methods taking a child class of `Object*`" TODO.

---

## 4. Godot master (4.9-dev), for the record

This is not actionable until it is released.

- `EditorInterface.get_class_icon` / `get_object_icon` could replace the editor-icon lookups that go through the theme by class name (9 matching lines; not checked one by one).
- `DisplayServer.clipboard_set_image` and the joint-force getters on `PhysicsServer3D` don't apply.

The `master Editor` CI job already covers 4.9-dev compilation for module builds.

---

## Suggested order

1. **Make the extension's `api_version` explicit and the manifest's `compatibility_minimum` match it** (§0). It decides what every other extension item costs.
2. **Replace the three calls compiled out under `deprecated=no`** (§1.3), and fix the comment in §1.5. Add `4.8-stable` to the CI matrix (§1.1).
3. **Clear the stale TODOs** in §3.3; one of them is a real bug.
4. **Take the free extension-build items** in §3.2.
5. **Prototype the async readback** in §3.4. Adopt `startup_func` from §3.1, but not the per-frame tick unless results are still applied before the draw.
6. **Then the profiling macros** (§3.5), the fixed-bug workarounds (§3.7) and the rest.

---

## Appendix: module version guards and the floor that makes each dead

There are 62 simple `GODOT_VERSION_MINOR` conditionals outside `thirdparty/`. "Lines in branch" counts the lines up to the matching `#else`, `#elif` or `#endif`.


| Dead from floor | Guard | Condition | Lines in branch |
|---|---|---|---|
| 4.2 | `editor/graph/voxel_graph_editor_node.cpp:26` | `#if GODOT_VERSION_MINOR >= 2` | 9 |
| 4.2 | `editor/graph/voxel_graph_editor_node.cpp:60` | `#if GODOT_VERSION_MINOR <= 1` | 3 |
| 4.2 | `util/godot/classes/graph_edit.cpp:15` | `#if GODOT_VERSION_MINOR <= 1` | 2 |
| 4.2 | `util/godot/classes/graph_edit.cpp:52` | `#if GODOT_VERSION_MINOR <= 1` | 2 |
| 4.2 | `util/godot/classes/graph_edit.cpp:75` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.2 | `util/godot/classes/graph_edit.cpp:83` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.2 | `util/godot/classes/graph_edit.cpp:91` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.2 | `util/godot/classes/graph_edit.cpp:99` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.2 | `util/godot/classes/graph_node.cpp:11` | `#if GODOT_VERSION_MINOR <= 1` | 4 |
| 4.2 | `util/godot/classes/graph_node.cpp:22` | `#if GODOT_VERSION_MINOR <= 1` | 2 |
| 4.2 | `util/godot/classes/graph_node.cpp:31` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.2 | `util/godot/core/gdvirtual.h:7` | `#if GODOT_VERSION_MINOR <= 1` | 1 |
| 4.3 | `util/godot/classes/editor_import_plugin.cpp:188` | `#if GODOT_VERSION_MINOR >= 3` | 3 |
| 4.3 | `util/godot/classes/editor_import_plugin.cpp:92` | `#if GODOT_VERSION_MINOR >= 3` | 3 |
| 4.3 | `util/godot/classes/editor_import_plugin.h:116` | `#if GODOT_VERSION_MINOR >= 3` | 1 |
| 4.3 | `util/godot/classes/editor_import_plugin.h:142` | `#if GODOT_VERSION_MINOR >= 3` | 1 |
| 4.3 | `util/godot/classes/graph_edit.cpp:111` | `#if GODOT_VERSION_MINOR < 3` | 3 |
| 4.3 | `util/godot/classes/graph_edit.cpp:8` | `#if GODOT_VERSION_MINOR <= 2` | 19 |
| 4.3 | `util/godot/classes/node.cpp:4` | `#if GODOT_VERSION_MINOR < 3` | 1 |
| 4.3 | `util/godot/classes/node.cpp:48` | `#if GODOT_VERSION_MINOR >= 3` | 13 |
| 4.3 | `util/godot/classes/node.cpp:65` | `#if GODOT_VERSION_MINOR >= 3` | 1 |
| 4.3 | `util/godot/classes/node.h:37` | `#if GODOT_VERSION_MINOR >= 3` | 1 |
| 4.3 | `util/godot/classes/rendering_device.cpp:187` | `#if GODOT_VERSION_MINOR <= 2` | 11 |
| 4.3 | `util/godot/classes/rendering_device.cpp:77` | `#if GODOT_VERSION_MINOR <= 2` | 1 |
| 4.3 | `util/godot/classes/shape_3d.h:9` | `#if GODOT_VERSION_MINOR <= 2` | 1 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.cpp:181` | `#if GODOT_VERSION_MINOR <= 3` | 5 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.cpp:27` | `#if GODOT_VERSION_MINOR >= 4` | 1 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.cpp:395` | `#if GODOT_VERSION_MINOR <= 3` | 2 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.cpp:453` | `#if GODOT_VERSION_MINOR <= 3` | 7 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.h:15` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.h:43` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.4 | `editor/graph/voxel_graph_node_dialog.h:74` | `#if GODOT_VERSION_MINOR <= 3` | 2 |
| 4.4 | `util/godot/classes/curve.h:17` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.4 | `util/godot/classes/editor_file_dialog.cpp:8` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.4 | `util/godot/classes/editor_import_plugin.cpp:71` | `#if GODOT_VERSION_MINOR >= 4` | 1 |
| 4.4 | `util/godot/classes/editor_import_plugin.h:105` | `#if GODOT_VERSION_MINOR >= 4` | 1 |
| 4.4 | `util/godot/classes/graph_edit.cpp:30` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.4 | `util/godot/classes/rendering_server.cpp:38` | `#if GODOT_VERSION_MINOR >= 4` | 7 |
| 4.4 | `util/godot/classes/rendering_server.cpp:80` | `#if GODOT_VERSION_MINOR >= 4` | 7 |
| 4.4 | `util/godot/classes/shape_3d.h:31` | `#if GODOT_VERSION_MINOR >= 4` | 1 |
| 4.4 | `util/godot/classes/tree_item.h:17` | `#if GODOT_VERSION_MINOR >= 4` | 1 |
| 4.4 | `util/godot/core/string_name.h:19` | `#if GODOT_VERSION_MINOR <= 3` | 1 |
| 4.5 | `util/godot/classes/editor_inspector.h:8` | `#if GODOT_VERSION_MINOR <= 4` | 1 |
| 4.5 | `util/godot/classes/editor_inspector_plugin.h:8` | `#if GODOT_VERSION_MINOR <= 4` | 1 |
| 4.5 | `util/godot/classes/editor_property.h:8` | `#if GODOT_VERSION_MINOR <= 4` | 1 |
| 4.5 | `util/godot/classes/editor_resource_picker.h:8` | `#if GODOT_VERSION_MINOR <= 4` | 1 |
| 4.5 | `util/godot/classes/editor_settings.h:8` | `#if GODOT_VERSION_MINOR <= 4` | 1 |
| 4.5 | `util/godot/core/string.h:68` | `#if GODOT_VERSION_MINOR >= 5` | 1 |
| 4.5 | `util/godot/direct_mesh_instance.cpp:125` | `#if GODOT_VERSION_MINOR == 4` | 2 |
| 4.5 | `util/godot/direct_multimesh_instance.cpp:117` | `#if GODOT_VERSION_MINOR == 4` | 2 |
| 4.6 | `util/godot/classes/display_server.h:7` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/godot/classes/physics_server_3d.h:32` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/godot/classes/physics_server_3d.h:7` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/godot/classes/rendering_device.cpp:17` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/godot/classes/rendering_server.h:35` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/godot/classes/rendering_server.h:7` | `#if GODOT_VERSION_MINOR <= 5` | 1 |
| 4.6 | `util/profiling.h:7` | `#if GODOT_VERSION_MAJOR >= 4 && GODOT_VERSION_MINOR >= 6` | 4 |
| 4.7 | `util/godot/classes/rendering_server.h:13` | `#if GODOT_VERSION_MINOR <= 6` | 1 |
| 4.7 | `util/godot/core/callable_mp.h:7` | `#if GODOT_VERSION_MINOR <= 6` | 1 |
| 4.7 | `util/godot/core/gdvirtual.h:11` | `#if GODOT_VERSION_MINOR <= 6` | 1 |
| 4.8 | `engine/voxel_engine.cpp:116` | `#if GODOT_VERSION_MINOR <= 7` | 12 |
| 4.8 | `util/godot/classes/physics_server_3d.h:15` | `#if GODOT_VERSION_MINOR <= 7` | 2 |
