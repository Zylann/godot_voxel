#include "test_voxel_mesher_blocky.h"
#include "../../meshers/blocky/blocky_baked_library.h"
#include "../../meshers/blocky/blocky_material_indexer.h"
#include "../../meshers/blocky/voxel_blocky_model_mesh.h"
#include "../../util/godot/core/array.h"
#include "../../util/math/ortho_basis.h"
#include "../../util/testing/test_macros.h"

namespace zylann::voxel::tests {

void test_voxel_blocky_mesh_model_generated_tangents() {
	// Mesh surface arrays without tangents, baked with tangents enabled, must get tangents generated from their UVs,
	// with one non-zero tangent per vertex.
	// Note: this goes through the arrays directly, because in Godot 4.7 an `ArrayMesh` returns placeholder tangents
	// from `surface_get_arrays` when none were given. Other mesh sources can still lack them.

	// Two triangles inside the cube (not on a side), so they are baked into the regular surface
	PackedVector3Array positions;
	positions.push_back(Vector3(0.2, 0.2, 0.5));
	positions.push_back(Vector3(0.8, 0.2, 0.5));
	positions.push_back(Vector3(0.8, 0.8, 0.5));
	positions.push_back(Vector3(0.2, 0.8, 0.5));

	PackedVector3Array normals;
	for (int i = 0; i < positions.size(); ++i) {
		normals.push_back(Vector3(0, 0, 1));
	}

	PackedVector2Array uvs;
	uvs.push_back(Vector2(0, 0));
	uvs.push_back(Vector2(1, 0));
	uvs.push_back(Vector2(1, 1));
	uvs.push_back(Vector2(0, 1));

	PackedInt32Array indices;
	indices.push_back(0);
	indices.push_back(1);
	indices.push_back(2);
	indices.push_back(0);
	indices.push_back(2);
	indices.push_back(3);

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = positions;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;

	StdVector<Array> surfaces;
	surfaces.push_back(arrays);
	StdVector<Ref<Material>> surface_materials;
	surface_materials.push_back(Ref<Material>());

	StdVector<Ref<Material>> indexed_materials;
	blocky::MaterialIndexer material_indexer{ indexed_materials };
	blocky::BakedModel baked_model;

	blocky::bake_mesh_geometry(
			to_span_const(surfaces),
			to_span_const(surface_materials),
			baked_model,
			true,
			material_indexer,
			math::ORTHOGONAL_BASIS_IDENTITY_INDEX,
			0.001f
	);

	const blocky::BakedModel::Surface &surface = baked_model.model.surfaces[0];

	ZN_TEST_ASSERT(surface.positions.size() == 4);
	ZN_TEST_ASSERT(surface.tangents.size() == surface.positions.size() * 4);

	for (unsigned int vi = 0; vi < surface.positions.size(); ++vi) {
		const float tx = surface.tangents[vi * 4 + 0];
		const float ty = surface.tangents[vi * 4 + 1];
		const float tz = surface.tangents[vi * 4 + 2];
		const float tw = surface.tangents[vi * 4 + 3];
		// U goes along +X in this mesh
		ZN_TEST_ASSERT(tx > 0.5f);
		ZN_TEST_ASSERT(Math::abs(ty) < 0.001f);
		ZN_TEST_ASSERT(Math::abs(tz) < 0.001f);
		ZN_TEST_ASSERT(tw == 1.f || tw == -1.f);
	}
}

} // namespace zylann::voxel::tests
