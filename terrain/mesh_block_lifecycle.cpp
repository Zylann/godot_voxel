#include "mesh_block_lifecycle.h"
#include "../meshers/mesh_block_task.h"
#include "../meshers/voxel_mesher.h"
#include "../util/errors.h"
#include "../util/godot/classes/node_3d.h"
#include "../util/godot/classes/scene_tree.h"
#include "../util/profiling.h"

#ifdef VOXEL_ENABLE_INSTANCER
#include "instancing/voxel_instancer.h"
#endif

namespace zylann::voxel {

MeshBlockMeshes build_mesh_block_meshes(VoxelEngine::BlockMeshOutput &ob, const VoxelMesher &mesher) {
	ZN_PROFILE_SCOPE();
	MeshBlockMeshes meshes;
	// TODO Candidate for temp allocator
	StdVector<uint16_t> material_indices;

	if (ob.has_mesh_resource) {
		// The mesh was already built as part of the threaded task
		meshes.mesh = ob.mesh;
		meshes.shadow_occluder_mesh = ob.shadow_occluder_mesh;
		// It can be empty
		material_indices = std::move(ob.mesh_material_indices);
	} else {
		// Can't build meshes in threads, do it here
		meshes.mesh = build_mesh(
				to_span_const(ob.surfaces.surfaces),
				ob.surfaces.primitive_type,
				ob.surfaces.mesh_flags,
				material_indices
		);
		meshes.shadow_occluder_mesh = build_mesh(ob.surfaces.shadow_occluder);
	}

	if (meshes.mesh.is_valid()) {
		const unsigned int surface_count = meshes.mesh->get_surface_count();
		ZN_ASSERT_RETURN_V(material_indices.size() >= surface_count, meshes);
		for (unsigned int surface_index = 0; surface_index < surface_count; ++surface_index) {
			const unsigned int material_index = material_indices[surface_index];
			Ref<Material> material = mesher.get_material_by_index(material_index);
			meshes.mesh->surface_set_material(surface_index, material);
		}
	}

	return meshes;
}

void set_mesh_block_collision_shape(
		VoxelMeshBlock &block,
		Ref<Shape3D> shape,
		const Node3D &terrain,
		const MeshBlockCollisionSettings &settings
) {
	bool debug_collisions = false;
	if (terrain.is_inside_tree()) {
		const SceneTree *scene_tree = terrain.get_tree();
#if DEBUG_ENABLED
		if (shape.is_valid()) {
			const Color debug_color = zylann::godot::get_shape_3d_default_color(*scene_tree);
			zylann::godot::set_shape_3d_debug_color(**shape, debug_color);
		}
#endif
		debug_collisions = scene_tree->is_debugging_collisions_hint();
	}

	block.set_collision_shape(shape, debug_collisions, &terrain, settings.margin);
	block.set_collision_layer(settings.layer);
	block.set_collision_mask(settings.mask);
}

#ifdef VOXEL_ENABLE_INSTANCER
void notify_instancer_mesh_block_enter(VoxelInstancer &instancer, const VoxelEngine::BlockMeshOutput &ob) {
	ZN_ASSERT_RETURN(ob.surfaces.surfaces.size() > 0);
	// TODO Support multi-surfaces in VoxelInstancer
	instancer.on_mesh_block_enter(
			ob.position,
			ob.lod,
			ob.surfaces.surfaces[0].arrays,
			ob.surfaces.collision_surface.submesh_vertex_end,
			ob.surfaces.collision_surface.submesh_index_end
	);
}
#endif

} // namespace zylann::voxel
