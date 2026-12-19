#include "test_simple_generators.h"
#include "../../generators/simple/voxel_generator_waves.h"
#include "../../storage/voxel_buffer.h"
#include "../../util/testing/test_macros.h"

namespace zylann::voxel::tests {

void test_generator_heightmap_deep_blocks_are_matter() {
	Ref<VoxelGeneratorWaves> generator;
	generator.instantiate();
	generator->set_channel(VoxelBuffer::CHANNEL_SDF);
	generator->set_height_start(0.f);
	generator->set_height_range(10.f);

	// Block entirely below the lowest the ground can go
	VoxelBuffer buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	buffer.create(16, 16, 16);
	generator->generate_block(VoxelGenerator::VoxelQueryData{ buffer, Vector3i(0, -64, 0), 0 });

	for (int z = 0; z < 16; z += 5) {
		for (int y = 0; y < 16; y += 5) {
			for (int x = 0; x < 16; x += 5) {
				// Must be matter, which is a negative distance. Zero would be treated as outside.
				ZN_TEST_ASSERT(buffer.get_voxel_f(x, y, z, VoxelBuffer::CHANNEL_SDF) < 0.f);
			}
		}
	}
}

} // namespace zylann::voxel::tests
