#ifndef VOXEL_TEST_TERRAIN_H
#define VOXEL_TEST_TERRAIN_H

namespace zylann::voxel::tests {

void test_voxel_terrain_streaming_meshing_collision();
void test_voxel_terrain_collisions_disabled();
void test_voxel_terrain_edit_save_reload();
void test_voxel_lod_terrain_octree_streaming_meshing_collision();
void test_voxel_lod_terrain_clipbox_streaming_meshing_collision();
void test_voxel_lod_terrain_octree_edit_save_reload();
void test_voxel_lod_terrain_clipbox_edit_save_reload();
void test_voxel_lod_terrain_collisions_disabled();
void test_voxel_terrain_blocky_shadow_occluder();
void test_voxel_lod_terrain_blocky_shadow_occluder();
void test_voxel_terrain_collision_settings();
void test_voxel_lod_terrain_collision_settings();
void test_voxel_lod_terrain_refinement_only_around_edits();
void test_voxel_lod_terrain_refinement_benchmark();

} // namespace zylann::voxel::tests

#endif // VOXEL_TEST_TERRAIN_H
