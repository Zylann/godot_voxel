#include "test_modifiers.h"
#include "../../modifiers/voxel_modifier_sphere.h"
#include "../../modifiers/voxel_modifier_stack.h"
#include "../../storage/voxel_buffer.h"
#include "../../util/testing/test_macros.h"

namespace zylann::voxel::tests {

void test_modifier_stack_covers_unaligned_aabb() {
	// A sphere whose AABB does not start on a voxel boundary. Its voxel box used to be built from floor(position) and
	// ceil(size), which can be one voxel short at the maximum edge.
	VoxelModifierStack stack;
	VoxelModifierSphere *sphere = stack.add_modifier<VoxelModifierSphere>(stack.allocate_id());
	sphere->set_operation(VoxelModifierSdf::OP_ADD);
	sphere->set_smoothness(0.f);
	sphere->set_transform(Transform3D(Basis(), Vector3(0.5, 0, 0)));
	// AABB extent is radius * 1.25, so it spans [-4.5, 5.5] on X
	sphere->set_radius(4.f);

	VoxelBuffer buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	buffer.create(16, 16, 16);
	buffer.set_channel_depth(VoxelBuffer::CHANNEL_SDF, VoxelBuffer::DEPTH_32_BIT);
	buffer.clear_channel_f(VoxelBuffer::CHANNEL_SDF, 100.f);
	buffer.decompress_channel(VoxelBuffer::CHANNEL_SDF);

	// One voxel per world unit, voxel 0 at -8
	stack.apply(buffer, AABB(Vector3(-8, -8, -8), Vector3(16, 16, 16)));

	// World X=5 is inside the AABB, 4.5 away from the sphere center, so its distance is 0.5
	const float sd = buffer.get_voxel_f(Vector3i(13, 8, 8), VoxelBuffer::CHANNEL_SDF);
	ZN_TEST_ASSERT(Math::abs(sd - 0.5f) < 0.001f);
	// Inside the sphere
	ZN_TEST_ASSERT(buffer.get_voxel_f(Vector3i(8, 8, 8), VoxelBuffer::CHANNEL_SDF) < 0.f);
}

} // namespace zylann::voxel::tests
