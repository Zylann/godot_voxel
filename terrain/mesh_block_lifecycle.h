#ifndef VOXEL_MESH_BLOCK_LIFECYCLE_H
#define VOXEL_MESH_BLOCK_LIFECYCLE_H

#include "../engine/voxel_engine.h"
#include "../util/godot/classes/array_mesh.h"
#include "../util/godot/classes/shape_3d.h"
#include "voxel_mesh_block.h"

// Steps of applying a mesh task result to a mesh block, shared by `VoxelTerrain` and `VoxelLodTerrain`.

namespace zylann::voxel {

class VoxelMesher;

struct MeshBlockMeshes {
	Ref<ArrayMesh> mesh;
	Ref<Mesh> shadow_occluder_mesh;
};

// Gets the rendering meshes of a mesh task output. They were built by the task if the renderer allows building them in
// threads, otherwise they are built here. Each surface gets its material from the mesher. The mesh is null when the
// output has no surface.
MeshBlockMeshes build_mesh_block_meshes(VoxelEngine::BlockMeshOutput &ob, const VoxelMesher &mesher);

// Sets the collision shape of a mesh block, with the terrain's collision settings, and the scene tree's debug
// collision options when the terrain is in the tree.
void set_mesh_block_collision_shape(
		VoxelMeshBlock &block,
		Ref<Shape3D> shape,
		const Node3D &terrain,
		const MeshBlockCollisionSettings &settings
);

#ifdef VOXEL_ENABLE_INSTANCER
class VoxelInstancer;
// Tells the instancer a mesh block has a surface, so it can generate instances on it. The output must have at least one
// surface.
void notify_instancer_mesh_block_enter(VoxelInstancer &instancer, const VoxelEngine::BlockMeshOutput &ob);
#endif

// Shadow casting mode of shadow occluder meshes. They only render into shadows, unless shown for debugging.
inline RenderingServerEnums::ShadowCastingSetting get_shadow_occluder_mode(const bool debug_draw_shadow_occluders) {
	return debug_draw_shadow_occluders ? RenderingServerEnums::SHADOW_CASTING_SETTING_ON
									   : RenderingServerEnums::SHADOW_CASTING_SETTING_SHADOWS_ONLY;
}

} // namespace zylann::voxel

#endif // VOXEL_MESH_BLOCK_LIFECYCLE_H
