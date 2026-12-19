#include "test_terrain.h"
#include <cmath>

#ifdef VOXEL_ENABLE_SMOOTH_MESHING

#include "../../edition/voxel_tool.h"
#include "../../engine/voxel_engine.h"
#include "../../generators/simple/voxel_generator_flat.h"
#include "../../meshers/blocky/voxel_blocky_library.h"
#include "../../meshers/blocky/voxel_blocky_model_cube.h"
#include "../../meshers/blocky/voxel_blocky_model_empty.h"
#include "../../meshers/blocky/voxel_mesher_blocky.h"
#include "../../meshers/transvoxel/voxel_mesher_transvoxel.h"
#include "../../storage/voxel_data.h"
#include "../../streams/voxel_stream_memory.h"
#include "../../terrain/fixed_lod/voxel_terrain.h"
#include "../../terrain/variable_lod/voxel_lod_terrain.h"
#include "../../util/godot/classes/scene_tree.h"
#include "../../util/godot/classes/time.h"
#include "../../util/godot/classes/window.h"
#include "../../util/io/log.h"
#include "../../util/string/format.h"
#include "../../util/testing/test_macros.h"
#include "../../util/thread/thread.h"

// These tests run terrain nodes inside the SceneTree, and drive frames by hand: each frame runs `VoxelEngine::process`
// and sends `NOTIFICATION_PROCESS` to the terrain. Viewers are registered directly with `VoxelEngine` rather than with
// `VoxelViewer` nodes, so they are added and removed immediately.
//
// They need the SceneTree root to be inside the tree, which is the case once the main loop runs (for example from a
// node's `_ready`, or from `_process` of a SceneTree script). It is not yet the case in `_init` or `_initialize` of a
// SceneTree script. In that case the tests print an error and do nothing.

namespace zylann::voxel::tests {

namespace {

// The flat generator puts the surface at this height. It is inside the mesh blocks at Y = 0, away from their borders,
// so those blocks have a mesh and the blocks above and below do not.
constexpr float SURFACE_HEIGHT = 8.5f;

// The terrains use 16-voxel data and mesh blocks.
constexpr int BLOCK_SIZE = 16;

// Far enough that nothing around the origin stays loaded.
const Vector3 FAR_AWAY_POSITION(4096, SURFACE_HEIGHT, 0);

constexpr uint64_t DEFAULT_TIMEOUT_MSEC = 30'000;

Node *get_test_root() {
	SceneTree *tree = SceneTree::get_singleton();
	if (tree == nullptr) {
		return nullptr;
	}
	Window *root = tree->get_root();
	if (root == nullptr || !root->is_inside_tree()) {
		return nullptr;
	}
	return root;
}

bool can_run_terrain_tests() {
	if (get_test_root() == nullptr) {
		ZN_PRINT_ERROR(
				"Terrain test skipped: it needs the SceneTree root inside the tree. Run tests from a node's "
				"_ready or from _process, not from _init or _initialize of a SceneTree script."
		);
		return false;
	}
	return true;
}

class TestViewer {
public:
	TestViewer(Vector3 position, unsigned int distance, bool requires_collisions) {
		VoxelEngine &ve = VoxelEngine::get_singleton();
		_id = ve.add_viewer();
		VoxelEngine::Viewer::Distances distances;
		distances.horizontal = distance;
		distances.vertical = distance;
		ve.set_viewer_distances(_id, distances);
		ve.set_viewer_requires_visuals(_id, true);
		ve.set_viewer_requires_collisions(_id, requires_collisions);
		ve.set_viewer_position(_id, position);
	}

	~TestViewer() {
		VoxelEngine::get_singleton().remove_viewer(_id);
	}

	void set_position(Vector3 position) {
		VoxelEngine::get_singleton().set_viewer_position(_id, position);
	}

private:
	ViewerID _id;
};

void run_frame(Node &terrain) {
	VoxelEngine::get_singleton().process();
	terrain.notification(Node::NOTIFICATION_PROCESS);
}

// Runs frames until `predicate` returns true. Returns false if it is still false after the timeout.
template <typename F>
bool run_frames_until(Node &terrain, F predicate, uint64_t timeout_msec = DEFAULT_TIMEOUT_MSEC) {
	const uint64_t start_time = Time::get_singleton()->get_ticks_msec();
	while (true) {
		run_frame(terrain);
		if (predicate()) {
			return true;
		}
		if (Time::get_singleton()->get_ticks_msec() - start_time > timeout_msec) {
			return false;
		}
		Thread::sleep_usec(1000);
	}
}

void run_frames_for(Node &terrain, uint64_t duration_msec) {
	run_frames_until(terrain, []() { return false; }, duration_msec);
}

Ref<VoxelGeneratorFlat> create_flat_generator() {
	Ref<VoxelGeneratorFlat> generator;
	generator.instantiate();
	generator->set_height(SURFACE_HEIGHT);
	return generator;
}

// Blocky terrain: cubes below the surface height, with shadow occluders on the bottom side of mesh blocks. The mesh
// block at Y = 0 has a visible top surface, and its bottom side is fully covered by cubes, so it gets an occluder.
Ref<VoxelGeneratorFlat> create_flat_blocky_generator() {
	Ref<VoxelGeneratorFlat> generator;
	generator.instantiate();
	generator->set_channel(VoxelBuffer::CHANNEL_TYPE);
	generator->set_voxel_type(1);
	generator->set_height(SURFACE_HEIGHT);
	return generator;
}

Ref<VoxelMesherBlocky> create_blocky_mesher_with_shadow_occluders() {
	Ref<VoxelBlockyLibrary> library;
	library.instantiate();
	{
		Ref<VoxelBlockyModelEmpty> air;
		air.instantiate();
		library->add_model(air);
	}
	{
		Ref<VoxelBlockyModelCube> cube;
		cube.instantiate();
		library->add_model(cube);
	}
	library->bake();

	Ref<VoxelMesherBlocky> mesher;
	mesher.instantiate();
	mesher->set_library(library);
	mesher->set_shadow_occluder_side(VoxelMesherBlocky::SIDE_NEGATIVE_Y, true);
	return mesher;
}

Ref<VoxelMesherTransvoxel> create_mesher() {
	Ref<VoxelMesherTransvoxel> mesher;
	mesher.instantiate();
	return mesher;
}

// Adds a node to the tree for the scope of a test, and frees it after.
template <typename T>
class ScopedNode {
public:
	ScopedNode(T *node) : _node(node) {
		Node *root = get_test_root();
		ZN_TEST_ASSERT(root != nullptr);
		root->add_child(_node);
	}

	~ScopedNode() {
		// Let pending tasks finish, so their results are not delivered to a node being destroyed in the middle of a
		// frame. Results arriving after the node is gone are dropped, which is also part of what we test.
		run_frames_for(*_node, 50);
		_node->get_parent()->remove_child(_node);
		memdelete(_node);
	}

	T &operator*() const {
		return *_node;
	}

	T *operator->() const {
		return _node;
	}

private:
	T *_node;
};

// Reads a block from the stream. If found, returns true and writes it into `out_voxels` when not null.
bool stream_has_block(VoxelStreamMemory &stream, Vector3i bpos, unsigned int lod_index, VoxelBuffer *out_voxels) {
	VoxelBuffer voxels(VoxelBuffer::ALLOCATOR_DEFAULT);
	VoxelBuffer &dst = out_voxels != nullptr ? *out_voxels : voxels;
	dst.create(Vector3iUtil::create(BLOCK_SIZE));
	VoxelStream::VoxelQueryData q{ dst, bpos, static_cast<uint8_t>(lod_index), VoxelStream::RESULT_ERROR };
	stream.load_voxel_block(q);
	return q.result == VoxelStream::RESULT_BLOCK_FOUND;
}

// A position above the surface, inside the mesh block at the origin, that the edit tests fill with matter.
const Vector3i EDITED_VOXEL_POSITION(8, 11, 8);

void add_sphere_at_edited_position(VoxelTool &vt) {
	vt.set_mode(VoxelTool::MODE_ADD);
	vt.do_sphere(Vector3(EDITED_VOXEL_POSITION) + Vector3(0, -1, 0), 4.f);
}

// VoxelTerrain

VoxelTerrain *create_voxel_terrain(bool generate_collisions, Ref<VoxelStream> stream) {
	VoxelTerrain *terrain = memnew(VoxelTerrain);
	terrain->set_name("TestVoxelTerrain");
	terrain->set_generator(create_flat_generator());
	terrain->set_mesher(create_mesher());
	terrain->set_generate_collisions(generate_collisions);
	terrain->set_max_view_distance(64);
	if (stream.is_valid()) {
		terrain->set_stream(stream);
	}
	return terrain;
}

Box3i get_box_around_origin_blocks(int radius_in_blocks) {
	return Box3i::from_min_max(
			Vector3iUtil::create(-radius_in_blocks * BLOCK_SIZE), Vector3iUtil::create(radius_in_blocks * BLOCK_SIZE)
	);
}

// Collision settings changed after blocks have collision shapes apply to those blocks, and to blocks created later.
template <typename TTerrain, typename FGetInfo>
void check_collision_settings_propagate(TTerrain &terrain, TestViewer &viewer, FGetInfo get_info) {
	const Vector3i surface_bpos(0, 0, 0);
	ZN_TEST_ASSERT(run_frames_until(terrain, [&get_info, surface_bpos]() {
		return get_info(surface_bpos).has_collision_shape;
	}));
	{
		const VoxelMeshBlockInfo info = get_info(surface_bpos);
		ZN_TEST_ASSERT(info.collision_layer == 1);
		ZN_TEST_ASSERT(info.collision_mask == 1);
	}

	const uint32_t layer = 0b0100;
	const uint32_t mask = 0b1010;
	const float margin = 0.125f;
	terrain.set_collision_layer(layer);
	terrain.set_collision_mask(mask);
	terrain.set_collision_margin(margin);
	{
		const VoxelMeshBlockInfo info = get_info(surface_bpos);
		ZN_TEST_ASSERT(info.collision_layer == layer);
		ZN_TEST_ASSERT(info.collision_mask == mask);
		ZN_TEST_ASSERT(std::abs(info.collision_margin - margin) < 0.0001f);
	}

	viewer.set_position(FAR_AWAY_POSITION);
	const Vector3i far_bpos = math::floor_to_int(FAR_AWAY_POSITION) >> 4;
	const Vector3i far_surface_bpos(far_bpos.x, 0, far_bpos.z);
	ZN_TEST_ASSERT(run_frames_until(terrain, [&get_info, far_surface_bpos]() {
		return get_info(far_surface_bpos).has_collision_shape;
	}));
	{
		const VoxelMeshBlockInfo info = get_info(far_surface_bpos);
		ZN_TEST_ASSERT(info.collision_layer == layer);
		ZN_TEST_ASSERT(info.collision_mask == mask);
		ZN_TEST_ASSERT(std::abs(info.collision_margin - margin) < 0.0001f);
	}
}

} // namespace

void test_voxel_terrain_streaming_meshing_collision() {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelTerrain> terrain(create_voxel_terrain(true, Ref<VoxelStream>()));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 48, true);

	const Vector3i surface_bpos(0, 0, 0);
	const Vector3i above_bpos(0, 2, 0);
	const Vector3i below_bpos(0, -2, 0);

	// Load and mesh around the viewer
	const bool loaded = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos);
		return terrain->is_area_meshed(get_box_around_origin_blocks(1)) && info.has_mesh && info.has_collision_shape;
	});
	ZN_TEST_ASSERT_MSG(loaded, "Terrain did not load and mesh around the viewer in time");

	ZN_TEST_ASSERT(terrain->has_data_block(surface_bpos));
	ZN_TEST_ASSERT(terrain->has_data_block(above_bpos));
	ZN_TEST_ASSERT(terrain->has_data_block(below_bpos));

	{
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos);
		ZN_TEST_ASSERT(info.exists);
		ZN_TEST_ASSERT(info.has_mesh);
		ZN_TEST_ASSERT(info.visible);
		ZN_TEST_ASSERT(info.has_collision_shape);
		ZN_TEST_ASSERT(info.collision_enabled);
	}
	// Air and solid blocks have no surface, so they are loaded but have neither mesh nor collision
	for (const Vector3i bpos : { above_bpos, below_bpos }) {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(bpos);
		ZN_TEST_ASSERT(info.exists);
		ZN_TEST_ASSERT(!info.has_mesh);
		ZN_TEST_ASSERT(!info.has_collision_shape);
	}

	{
		StdVector<Vector3i> meshed_positions;
		terrain->get_meshed_block_positions(meshed_positions);
		ZN_TEST_ASSERT(meshed_positions.size() > 0);
		for (const Vector3i bpos : meshed_positions) {
			// Transvoxel needs neighbor voxels, so the block below the surface one can have a mesh too
			ZN_TEST_ASSERT_MSG(bpos.y == 0 || bpos.y == -1, "Only blocks near the surface should have a mesh");
		}
	}

	// Data and meshes are unloaded when the viewer moves away, and load at the new location
	viewer.set_position(FAR_AWAY_POSITION);
	const Vector3i far_bpos = math::floor_to_int(FAR_AWAY_POSITION) >> 4;
	const Vector3i far_surface_bpos(far_bpos.x, 0, far_bpos.z);

	const bool moved = run_frames_until(*terrain, [&terrain, surface_bpos, far_surface_bpos]() {
		return !terrain->has_data_block(surface_bpos) && !terrain->get_mesh_block_info(surface_bpos).exists &&
				terrain->get_mesh_block_info(far_surface_bpos).has_mesh;
	});
	ZN_TEST_ASSERT_MSG(moved, "Terrain did not follow the viewer in time");
	ZN_TEST_ASSERT(terrain->get_mesh_block_info(far_surface_bpos).has_collision_shape);
}

void test_voxel_terrain_collisions_disabled() {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelTerrain> terrain(create_voxel_terrain(false, Ref<VoxelStream>()));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 32, true);

	const Vector3i surface_bpos(0, 0, 0);
	const bool meshed = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		return terrain->get_mesh_block_info(surface_bpos).has_mesh;
	});
	ZN_TEST_ASSERT(meshed);
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(surface_bpos).has_collision_shape);
}

void test_voxel_terrain_edit_save_reload() {
	if (!can_run_terrain_tests()) {
		return;
	}
	Ref<VoxelStreamMemory> stream;
	stream.instantiate();

	ScopedNode<VoxelTerrain> terrain(create_voxel_terrain(true, stream));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 32, true);

	const Vector3i surface_bpos(0, 0, 0);
	const Box3i edit_area = Box3i::from_center_extents(EDITED_VOXEL_POSITION, Vector3i(6, 6, 6));

	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, edit_area]() { return terrain->is_area_meshed(edit_area); }));

	Ref<VoxelTool> vt = terrain->get_voxel_tool();
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) > 0.f);
	add_sphere_at_edited_position(**vt);
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) < 0.f);
	// Nothing was saved yet
	ZN_TEST_ASSERT(!stream_has_block(**stream, surface_bpos, 0, nullptr));

	// The edited block is saved when it unloads
	viewer.set_position(FAR_AWAY_POSITION);
	const bool saved = run_frames_until(*terrain, [&terrain, &stream, surface_bpos]() {
		return !terrain->has_data_block(surface_bpos) && stream_has_block(**stream, surface_bpos, 0, nullptr);
	});
	ZN_TEST_ASSERT_MSG(saved, "Edited block was not saved when unloaded");
	{
		VoxelBuffer saved_voxels(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(stream_has_block(**stream, surface_bpos, 0, &saved_voxels));
		const Vector3i rpos = EDITED_VOXEL_POSITION - surface_bpos * BLOCK_SIZE;
		ZN_TEST_ASSERT(saved_voxels.get_voxel_f(rpos, VoxelBuffer::CHANNEL_SDF) < 0.f);
	}
	// Unedited blocks are not saved
	ZN_TEST_ASSERT(!stream_has_block(**stream, Vector3i(0, 2, 0), 0, nullptr));

	// Coming back loads the edit from the stream
	viewer.set_position(Vector3(0, SURFACE_HEIGHT, 0));
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, edit_area]() { return terrain->is_area_meshed(edit_area); }));
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) < 0.f);
}

void test_voxel_terrain_blocky_shadow_occluder() {
	if (!can_run_terrain_tests()) {
		return;
	}
	VoxelTerrain *terrain_node = memnew(VoxelTerrain);
	terrain_node->set_generator(create_flat_blocky_generator());
	terrain_node->set_mesher(create_blocky_mesher_with_shadow_occluders());
	terrain_node->set_max_view_distance(64);
	ScopedNode<VoxelTerrain> terrain(terrain_node);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 32, false);

	const Vector3i surface_bpos(0, 0, 0);
	const bool meshed = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos);
		return info.has_mesh && info.has_shadow_occluder;
	});
	ZN_TEST_ASSERT_MSG(meshed, "Blocky mesh block did not get a mesh and a shadow occluder in time");
	// Air above has neither
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(0, 2, 0)).has_shadow_occluder);

	viewer.set_position(FAR_AWAY_POSITION);
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, surface_bpos]() {
		return !terrain->get_mesh_block_info(surface_bpos).exists;
	}));
}

// VoxelLodTerrain

namespace {

VoxelLodTerrain *create_voxel_lod_terrain(
		VoxelLodTerrain::StreamingSystem streaming_system,
		bool generate_collisions,
		Ref<VoxelStream> stream
) {
	VoxelLodTerrain *terrain = memnew(VoxelLodTerrain);
	terrain->set_name("TestVoxelLodTerrain");
	terrain->set_streaming_system(streaming_system);
	terrain->set_generator(create_flat_generator());
	terrain->set_mesher(create_mesher());
	terrain->set_lod_count(3);
	terrain->set_view_distance(128);
	terrain->set_generate_collisions(generate_collisions);
	if (stream.is_valid()) {
		terrain->set_stream(stream);
	}
	return terrain;
}

bool lod_terrain_has_any_mesh_at_lod(const VoxelLodTerrain &terrain, unsigned int lod_index, int radius_in_blocks) {
	Vector3i bpos;
	for (bpos.z = -radius_in_blocks; bpos.z <= radius_in_blocks; ++bpos.z) {
		for (bpos.x = -radius_in_blocks; bpos.x <= radius_in_blocks; ++bpos.x) {
			for (bpos.y = -1; bpos.y <= 0; ++bpos.y) {
				if (terrain.get_mesh_block_info(bpos, lod_index).has_mesh) {
					return true;
				}
			}
		}
	}
	return false;
}

void test_voxel_lod_terrain_streaming_meshing_collision(VoxelLodTerrain::StreamingSystem streaming_system) {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelLodTerrain> terrain(create_voxel_lod_terrain(streaming_system, true, Ref<VoxelStream>()));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 128, true);

	const Vector3i surface_bpos(0, 0, 0);
	const Box3i near_box = Box3i::from_center_extents(Vector3i(0, int(SURFACE_HEIGHT), 0), Vector3i(8, 4, 8));

	const bool loaded = run_frames_until(*terrain, [&terrain, surface_bpos, near_box]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos, 0);
		return terrain->is_area_meshed(near_box, 0) && info.has_mesh && info.visible && info.has_collision_shape &&
				lod_terrain_has_any_mesh_at_lod(*terrain, 1, 6);
	});
	ZN_TEST_ASSERT_MSG(loaded, "LOD terrain did not load and mesh around the viewer in time");

	const VoxelData &data = terrain->get_storage();
	ZN_TEST_ASSERT(data.has_block(surface_bpos, 0));
	{
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos, 0);
		ZN_TEST_ASSERT(info.collision_enabled);
	}
	// Blocks without a surface don't get a mesh block
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(0, 2, 0), 0).has_mesh);

	// Moving away unloads the area, and loads the new one
	viewer.set_position(FAR_AWAY_POSITION);
	const Vector3i far_bpos = math::floor_to_int(FAR_AWAY_POSITION) >> 4;
	const Vector3i far_surface_bpos(far_bpos.x, 0, far_bpos.z);

	const bool moved = run_frames_until(*terrain, [&terrain, &data, surface_bpos, far_surface_bpos]() {
		return !data.has_block(surface_bpos, 0) && !terrain->get_mesh_block_info(surface_bpos, 0).exists &&
				terrain->get_mesh_block_info(far_surface_bpos, 0).has_mesh &&
				terrain->get_mesh_block_info(far_surface_bpos, 0).visible;
	});
	ZN_TEST_ASSERT_MSG(moved, "LOD terrain did not follow the viewer in time");
}

void test_voxel_lod_terrain_edit_save_reload(VoxelLodTerrain::StreamingSystem streaming_system) {
	if (!can_run_terrain_tests()) {
		return;
	}
	Ref<VoxelStreamMemory> stream;
	stream.instantiate();

	ScopedNode<VoxelLodTerrain> terrain(create_voxel_lod_terrain(streaming_system, true, stream));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 128, true);

	const Vector3i surface_bpos(0, 0, 0);
	const Box3i edit_area = Box3i::from_center_extents(EDITED_VOXEL_POSITION, Vector3i(6, 6, 6));
	const VoxelData &data = terrain->get_storage();

	// Wait for LOD 0 to be meshed, and for the data blocks the edit cascades to at every LOD
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, &data, edit_area]() {
		for (unsigned int lod_index = 0; lod_index < data.get_lod_count(); ++lod_index) {
			if (!data.has_block(Vector3i(), lod_index)) {
				return false;
			}
		}
		return terrain->is_area_meshed(edit_area, 0);
	}));

	Ref<VoxelTool> vt = terrain->get_voxel_tool();
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) > 0.f);
	add_sphere_at_edited_position(**vt);
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) < 0.f);

	// The edit is remeshed. Mesh blocks around it go out of date, then up to date again.
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, edit_area]() {
		return terrain->is_area_meshed(edit_area, 0);
	}));

	// Edited blocks are saved when they unload, at LOD 0 and at the LODs the edit propagated to
	viewer.set_position(FAR_AWAY_POSITION);
	const bool saved = run_frames_until(*terrain, [&data, &stream, surface_bpos]() {
		return !data.has_block(surface_bpos, 0) && stream_has_block(**stream, surface_bpos, 0, nullptr);
	});
	ZN_TEST_ASSERT_MSG(saved, "Edited block was not saved when unloaded");
	{
		VoxelBuffer saved_voxels(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(stream_has_block(**stream, surface_bpos, 0, &saved_voxels));
		const Vector3i rpos = EDITED_VOXEL_POSITION - surface_bpos * BLOCK_SIZE;
		ZN_TEST_ASSERT(saved_voxels.get_voxel_f(rpos, VoxelBuffer::CHANNEL_SDF) < 0.f);
	}
	ZN_TEST_ASSERT(!stream_has_block(**stream, Vector3i(0, 2, 0), 0, nullptr));

	// Coming back loads the edit from the stream
	viewer.set_position(Vector3(0, SURFACE_HEIGHT, 0));
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, edit_area]() {
		return terrain->is_area_meshed(edit_area, 0);
	}));
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) < 0.f);
}

} // namespace

void test_voxel_lod_terrain_octree_streaming_meshing_collision() {
	test_voxel_lod_terrain_streaming_meshing_collision(VoxelLodTerrain::STREAMING_SYSTEM_LEGACY_OCTREE);
}

void test_voxel_lod_terrain_clipbox_streaming_meshing_collision() {
	test_voxel_lod_terrain_streaming_meshing_collision(VoxelLodTerrain::STREAMING_SYSTEM_CLIPBOX);
}

void test_voxel_lod_terrain_octree_edit_save_reload() {
	test_voxel_lod_terrain_edit_save_reload(VoxelLodTerrain::STREAMING_SYSTEM_LEGACY_OCTREE);
}

void test_voxel_lod_terrain_clipbox_edit_save_reload() {
	test_voxel_lod_terrain_edit_save_reload(VoxelLodTerrain::STREAMING_SYSTEM_CLIPBOX);
}

void test_voxel_lod_terrain_collisions_disabled() {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelLodTerrain> terrain(
			create_voxel_lod_terrain(VoxelLodTerrain::STREAMING_SYSTEM_CLIPBOX, false, Ref<VoxelStream>())
	);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 64, true);

	const Vector3i surface_bpos(0, 0, 0);
	ZN_TEST_ASSERT(run_frames_until(*terrain, [&terrain, surface_bpos]() {
		return terrain->get_mesh_block_info(surface_bpos, 0).has_mesh;
	}));
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(surface_bpos, 0).has_collision_shape);
}

void test_voxel_lod_terrain_blocky_shadow_occluder() {
	if (!can_run_terrain_tests()) {
		return;
	}
	VoxelLodTerrain *terrain_node = memnew(VoxelLodTerrain);
	terrain_node->set_generator(create_flat_blocky_generator());
	terrain_node->set_mesher(create_blocky_mesher_with_shadow_occluders());
	terrain_node->set_lod_count(2);
	terrain_node->set_view_distance(64);
	ScopedNode<VoxelLodTerrain> terrain(terrain_node);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 64, false);

	const Vector3i surface_bpos(0, 0, 0);
	const bool meshed = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos, 0);
		return info.has_mesh && info.has_shadow_occluder && info.visible;
	});
	ZN_TEST_ASSERT_MSG(meshed, "Blocky LOD mesh block did not get a mesh and a shadow occluder in time");
}

void test_voxel_terrain_collision_settings() {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelTerrain> terrain(create_voxel_terrain(true, Ref<VoxelStream>()));
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 32, true);
	check_collision_settings_propagate(*terrain, viewer, [&terrain](Vector3i bpos) {
		return terrain->get_mesh_block_info(bpos);
	});
}

void test_voxel_lod_terrain_collision_settings() {
	if (!can_run_terrain_tests()) {
		return;
	}
	ScopedNode<VoxelLodTerrain> terrain(
			create_voxel_lod_terrain(VoxelLodTerrain::STREAMING_SYSTEM_CLIPBOX, true, Ref<VoxelStream>())
	);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 64, true);
	check_collision_settings_propagate(*terrain, viewer, [&terrain](Vector3i bpos) {
		return terrain->get_mesh_block_info(bpos, 0);
	});
}

namespace {

bool lod_terrain_has_visible_mesh_at_lod(const VoxelLodTerrain &terrain, unsigned int lod_index, int radius_in_blocks) {
	Vector3i bpos;
	for (bpos.z = -radius_in_blocks; bpos.z <= radius_in_blocks; ++bpos.z) {
		for (bpos.x = -radius_in_blocks; bpos.x <= radius_in_blocks; ++bpos.x) {
			for (bpos.y = -1; bpos.y <= 0; ++bpos.y) {
				const VoxelMeshBlockInfo info = terrain.get_mesh_block_info(bpos, lod_index);
				if (info.has_mesh && info.visible) {
					return true;
				}
			}
		}
	}
	return false;
}

} // namespace

void test_voxel_lod_terrain_refinement_only_around_edits() {
	if (!can_run_terrain_tests()) {
		return;
	}
	VoxelLodTerrain *terrain_node =
			create_voxel_lod_terrain(VoxelLodTerrain::STREAMING_SYSTEM_LEGACY_OCTREE, false, Ref<VoxelStream>());
	terrain_node->set_lod_count(4);
	terrain_node->set_full_load_mode_enabled(true);
	terrain_node->set_refinement_lod(2);
	ScopedNode<VoxelLodTerrain> terrain(terrain_node);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), 128, false);

	// Unedited terrain stops at the refinement LOD, even next to the viewer.
	// Without refinement, LOD 0 would show within 3 blocks of the viewer.
	const Vector3i surface_bpos(0, 0, 0);
	const bool coarse_loaded = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos, 2);
		return info.has_mesh && info.visible;
	});
	ZN_TEST_ASSERT_MSG(coarse_loaded, "LOD terrain did not mesh the refinement LOD in time");
	run_frames_for(*terrain, 300);
	ZN_TEST_ASSERT(!lod_terrain_has_visible_mesh_at_lod(*terrain, 0, 4));
	ZN_TEST_ASSERT(!lod_terrain_has_visible_mesh_at_lod(*terrain, 1, 2));
	ZN_TEST_ASSERT(terrain->get_mesh_block_info(surface_bpos, 2).visible);

	// Editing refines the edited block down to LOD 0
	Ref<VoxelTool> vt = terrain->get_voxel_tool();
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) > 0.f);
	add_sphere_at_edited_position(**vt);
	ZN_TEST_ASSERT(vt->get_voxel_f(EDITED_VOXEL_POSITION) < 0.f);

	const bool refined = run_frames_until(*terrain, [&terrain, surface_bpos]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(surface_bpos, 0);
		return info.has_mesh && info.visible;
	});
	ZN_TEST_ASSERT_MSG(refined, "Edited block was not refined to LOD 0 in time");
	run_frames_for(*terrain, 300);

	// Refinement stays around the edit: neighbors are graded, blocks further away stay coarse
	ZN_TEST_ASSERT(terrain->get_mesh_block_info(surface_bpos, 0).visible);
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(3, 0, 0), 0).visible);
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(0, 0, 3), 0).visible);
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(-3, 0, 0), 0).visible);
	ZN_TEST_ASSERT(!terrain->get_mesh_block_info(Vector3i(-3, 0, -3), 0).visible);

	// Disabling refinement goes back to distance-based LOD, which shows LOD 0 everywhere around the viewer
	terrain->set_refinement_lod(0);
	const bool unrefined = run_frames_until(*terrain, [&terrain]() {
		const VoxelMeshBlockInfo info = terrain->get_mesh_block_info(Vector3i(-2, 0, -2), 0);
		return info.has_mesh && info.visible;
	});
	ZN_TEST_ASSERT_MSG(unrefined, "Disabling refinement did not bring back LOD 0 around the viewer");
}

namespace {

struct RefinementBenchmarkResult {
	FixedArray<unsigned int, constants::MAX_LOD> visible_blocks_per_lod;
	unsigned int visible_blocks = 0;
	unsigned int mesh_blocks = 0;
	unsigned int data_blocks = 0;
	uint64_t settle_time_msec = 0;
};

// Counts visible mesh blocks of the flat test terrain (whose surface is in the Y = 0 layer of blocks).
void count_visible_blocks(const VoxelLodTerrain &terrain, int view_distance, RefinementBenchmarkResult &result) {
	result.visible_blocks = 0;
	for (unsigned int lod_index = 0; lod_index < static_cast<unsigned int>(terrain.get_lod_count()); ++lod_index) {
		const int r = view_distance / (BLOCK_SIZE << lod_index) + 1;
		unsigned int count = 0;
		Vector3i bpos;
		for (bpos.z = -r; bpos.z <= r; ++bpos.z) {
			for (bpos.x = -r; bpos.x <= r; ++bpos.x) {
				for (bpos.y = -1; bpos.y <= 0; ++bpos.y) {
					const VoxelMeshBlockInfo info = terrain.get_mesh_block_info(bpos, lod_index);
					if (info.has_mesh && info.visible) {
						++count;
					}
				}
			}
		}
		result.visible_blocks_per_lod[lod_index] = count;
		result.visible_blocks += count;
	}
}

// Runs a terrain with an edit next to the viewer until its visible blocks stop changing.
RefinementBenchmarkResult run_refinement_benchmark(int refinement_lod) {
	const int lod_count = 6;
	const int view_distance = 512;

	VoxelLodTerrain *terrain_node =
			create_voxel_lod_terrain(VoxelLodTerrain::STREAMING_SYSTEM_LEGACY_OCTREE, false, Ref<VoxelStream>());
	terrain_node->set_lod_count(lod_count);
	terrain_node->set_view_distance(view_distance);
	terrain_node->set_full_load_mode_enabled(true);
	terrain_node->set_refinement_lod(refinement_lod);
	ScopedNode<VoxelLodTerrain> terrain(terrain_node);
	TestViewer viewer(Vector3(0, SURFACE_HEIGHT, 0), view_distance, false);

	Ref<VoxelTool> vt = terrain->get_voxel_tool();
	add_sphere_at_edited_position(**vt);

	RefinementBenchmarkResult result;
	const uint64_t start_time = Time::get_singleton()->get_ticks_msec();
	uint64_t last_change_time = start_time;
	unsigned int prev_visible = 0;
	unsigned int prev_mesh_blocks = 0;

	// Settled once the edited block is visible at LOD 0 and nothing changed for a while
	const bool settled = run_frames_until(*terrain, [&]() {
		count_visible_blocks(*terrain, view_distance, result);
		const unsigned int mesh_blocks = static_cast<int>(terrain->call("debug_get_mesh_block_count"));
		const uint64_t now = Time::get_singleton()->get_ticks_msec();
		if (result.visible_blocks != prev_visible || mesh_blocks != prev_mesh_blocks) {
			prev_visible = result.visible_blocks;
			prev_mesh_blocks = mesh_blocks;
			last_change_time = now;
		}
		return terrain->get_mesh_block_info(Vector3i(), 0).visible && now - last_change_time > 1000;
	});
	ZN_TEST_ASSERT_MSG(settled, "Benchmark terrain did not settle in time");

	result.mesh_blocks = static_cast<int>(terrain->call("debug_get_mesh_block_count"));
	result.data_blocks = terrain->get_storage().get_block_count();
	result.settle_time_msec = last_change_time - start_time;
	return result;
}

void print_refinement_benchmark_result(const char *name, const RefinementBenchmarkResult &r) {
	zylann::print_line(format(
			"{}: visible blocks {} (LOD0 {}, LOD1 {}, LOD2 {}, LOD3 {}, LOD4 {}, LOD5 {}), mesh blocks {}, data blocks "
			"{}, settled in {} ms",
			name,
			r.visible_blocks,
			r.visible_blocks_per_lod[0],
			r.visible_blocks_per_lod[1],
			r.visible_blocks_per_lod[2],
			r.visible_blocks_per_lod[3],
			r.visible_blocks_per_lod[4],
			r.visible_blocks_per_lod[5],
			r.mesh_blocks,
			r.data_blocks,
			r.settle_time_msec
	));
}

} // namespace

// Compares the cost of a world whose finest voxels are 1/16 of a base voxel (LOD 4), with an edit next to the viewer:
// - "uniform": LOD 0 everywhere near the viewer, which is what fine voxels cost without refinement.
// - "refined": unedited terrain stops at LOD 4, and only the edit refines to LOD 0.
void test_voxel_lod_terrain_refinement_benchmark() {
	if (!can_run_terrain_tests()) {
		return;
	}
	const RefinementBenchmarkResult uniform = run_refinement_benchmark(0);
	const RefinementBenchmarkResult refined = run_refinement_benchmark(4);
	print_refinement_benchmark_result("Refinement benchmark, uniform", uniform);
	print_refinement_benchmark_result("Refinement benchmark, refined", refined);

	// Both show the edit at full detail
	ZN_TEST_ASSERT(uniform.visible_blocks_per_lod[0] > 0);
	ZN_TEST_ASSERT(refined.visible_blocks_per_lod[0] > 0);
	// Refined detail stays around the edit
	ZN_TEST_ASSERT(refined.visible_blocks_per_lod[0] * 4 <= uniform.visible_blocks_per_lod[0]);
	ZN_TEST_ASSERT(refined.mesh_blocks < uniform.mesh_blocks);
}

} // namespace zylann::voxel::tests

#endif // VOXEL_ENABLE_SMOOTH_MESHING
