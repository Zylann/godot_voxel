#ifndef VOXEL_BLOCKY_MODEL_MESH_H
#define VOXEL_BLOCKY_MODEL_MESH_H

#include "voxel_blocky_model.h"

namespace zylann::voxel {

// Model using a mesh for visuals
class VoxelBlockyModelMesh : public VoxelBlockyModel {
	GDCLASS(VoxelBlockyModelMesh, VoxelBlockyModel)
public:
	void set_mesh(Ref<Mesh> mesh);
	Ref<Mesh> get_mesh() const {
		return _mesh;
	}

	void bake(blocky::ModelBakingContext &ctx) const override;
	bool is_empty() const override;

	Ref<Mesh> get_preview_mesh() const override;

	void set_side_vertex_tolerance(float tolerance);
	float get_side_vertex_tolerance() const;

	void set_side_cutout_enabled(bool enabled);
	bool is_side_cutout_enabled() const;

private:
	static void _bind_methods();

	Ref<Mesh> _mesh;
	// Margin near sides of the voxel where triangles will be considered to be "on the side". Those triangles will
	// be processed by the neighbor side culling system.
	float _side_vertex_tolerance = 0.001f;
	bool _side_cutout_enabled = false;
};

void rotate_mesh_arrays(Span<Vector3f> vertices, Span<Vector3f> normals, Span<float> tangents, const Basis3f &basis);

namespace blocky {

struct BakedModel;
struct MaterialIndexer;

// Bakes mesh surfaces given as arrays (in the layout of `Mesh::surface_get_arrays`) into `baked_data`.
void bake_mesh_geometry(
		const Span<const Array> surfaces,
		const Span<const Ref<Material>> materials,
		BakedModel &baked_data,
		const bool bake_tangents,
		MaterialIndexer &material_indexer,
		const unsigned int ortho_rotation,
		const float side_vertex_tolerance
);

} // namespace blocky

} // namespace zylann::voxel

#endif // VOXEL_BLOCKY_MODEL_MESH_H
