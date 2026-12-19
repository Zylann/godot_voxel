#include "test_region_file.h"
#include "../../streams/region/region_file.h"
#include "../../streams/region/voxel_stream_region_files.h"
#include "../../util/containers/std_unordered_map.h"
#include "../../util/godot/classes/file_access.h"
#include "../../util/godot/core/random_pcg.h"
#include "../../util/string/format.h"
#include "../../util/testing/test_directory.h"
#include "../../util/testing/test_macros.h"
#include "test_util.h"

namespace zylann::voxel::tests {

void test_region_file() {
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;
	const char *region_file_name = "test_region_file.vxr";
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	String region_file_path = test_dir.get_path().path_join(region_file_name);

	struct RandomBlockGenerator {
		RandomPCG rng;

		RandomBlockGenerator() {
			rng.seed(131183);
		}

		void generate(VoxelBuffer &buffer) {
			buffer.create(Vector3iUtil::create(block_size));
			const unsigned int channel_index = 0;
			buffer.set_channel_depth(channel_index, VoxelBuffer::DEPTH_16_BIT);

			const float r = rng.randf();

			if (r < 0.2f) {
				// Every so often, make a uniform block
				buffer.clear_channel(channel_index, rng.rand() % 256);

			} else if (r < 0.4f) {
				// Every so often, make a semi-uniform block
				buffer.clear_channel(channel_index, rng.rand() % 256);
				const int ymax = rng.rand() % buffer.get_size().y;
				for (int z = 0; z < buffer.get_size().z; ++z) {
					for (int x = 0; x < buffer.get_size().x; ++x) {
						for (int y = 0; y < ymax; ++y) {
							buffer.set_voxel(rng.rand() % 256, x, y, z, channel_index);
						}
					}
				}

			} else {
				// Make a block with enough data to take some significant space even if compressed
				for (int z = 0; z < buffer.get_size().z; ++z) {
					for (int x = 0; x < buffer.get_size().x; ++x) {
						for (int y = 0; y < buffer.get_size().y; ++y) {
							buffer.set_voxel(rng.rand() % 256, x, y, z, channel_index);
						}
					}
				}
			}
		}
	};

	RandomBlockGenerator generator;

	// Create a block of voxels
	VoxelBuffer voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	generator.generate(voxel_buffer);

	{
		RegionFile region_file;

		// Configure region format
		RegionFormat region_format = region_file.get_format();
		region_format.block_size_po2 = block_size_po2;
		for (unsigned int channel_index = 0; channel_index < VoxelBuffer::MAX_CHANNELS; ++channel_index) {
			region_format.channel_depths[channel_index] = voxel_buffer.get_channel_depth(channel_index);
		}
		ZN_TEST_ASSERT(region_file.set_format(region_format));

		// Open file
		const Error open_error = region_file.open(region_file_path, true);
		ZN_TEST_ASSERT(open_error == OK);

		// Save block
		const Error save_error =
				region_file.save_block(Vector3i(1, 2, 3), voxel_buffer, CompressedData::COMPRESSION_LZ4);
		ZN_TEST_ASSERT(save_error == OK);

		// Read back
		VoxelBuffer loaded_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
		const Error load_error = region_file.load_block(Vector3i(1, 2, 3), loaded_voxel_buffer);
		ZN_TEST_ASSERT(load_error == OK);

		// Must be equal
		ZN_TEST_ASSERT(voxel_buffer.equals(loaded_voxel_buffer));
	}
	// Load again but using a new region file object
	{
		RegionFile region_file;

		// Open file
		const Error open_error = region_file.open(region_file_path, false);
		ZN_TEST_ASSERT(open_error == OK);

		// Read back
		VoxelBuffer loaded_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
		const Error load_error = region_file.load_block(Vector3i(1, 2, 3), loaded_voxel_buffer);
		ZN_TEST_ASSERT(load_error == OK);

		// Must be equal
		ZN_TEST_ASSERT(voxel_buffer.equals(loaded_voxel_buffer));
	}
	// Save many blocks
	{
		RegionFile region_file;

		// Open file
		const Error open_error = region_file.open(region_file_path, false);
		ZN_TEST_ASSERT(open_error == OK);

		RandomPCG rng;

		struct Chunk {
			VoxelBuffer voxels;
			Chunk() : voxels(VoxelBuffer::ALLOCATOR_DEFAULT) {}
		};

		StdUnorderedMap<Vector3i, Chunk> buffers;
		const Vector3i region_size = region_file.get_format().region_size;

		for (int i = 0; i < 1000; ++i) {
			const Vector3i pos = Vector3i( //
					rng.rand() % uint32_t(region_size.x), //
					rng.rand() % uint32_t(region_size.y), //
					rng.rand() % uint32_t(region_size.z) //
			);
			generator.generate(voxel_buffer);

			// Save block
			const Error save_error = region_file.save_block(pos, voxel_buffer, CompressedData::COMPRESSION_LZ4);
			ZN_TEST_ASSERT(save_error == OK);

			// Note, the same position can occur twice, we just overwrite
			buffers[pos].voxels = std::move(voxel_buffer);
		}

		// Read back
		for (auto it = buffers.begin(); it != buffers.end(); ++it) {
			VoxelBuffer loaded_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
			const Error load_error = region_file.load_block(it->first, loaded_voxel_buffer);
			ZN_TEST_ASSERT(load_error == OK);
			ZN_TEST_ASSERT(it->second.voxels.equals(loaded_voxel_buffer));
		}

		const Error close_error = region_file.close();
		ZN_TEST_ASSERT(close_error == OK);

		// Open file
		const Error open_error2 = region_file.open(region_file_path, false);
		ZN_TEST_ASSERT(open_error2 == OK);

		// Read back again
		for (auto it = buffers.begin(); it != buffers.end(); ++it) {
			VoxelBuffer loaded_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
			const Error load_error = region_file.load_block(it->first, loaded_voxel_buffer);
			ZN_TEST_ASSERT(load_error == OK);
			ZN_TEST_ASSERT(it->second.voxels.equals(loaded_voxel_buffer));
		}
	}
}

void test_region_file_corrupt() {
	// A truncated region file must make block loads and saves fail with an error, not crash the process.
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	const String region_file_path = test_dir.get_path().path_join("test_region_file_corrupt.vxr");

	// Blocks of noise take several sectors even when compressed
	struct L {
		static void make_noise_block(VoxelBuffer &buffer, uint64_t seed) {
			RandomPCG rng;
			rng.seed(seed);
			buffer.create(Vector3iUtil::create(block_size));
			buffer.set_channel_depth(0, VoxelBuffer::DEPTH_16_BIT);
			Vector3i pos;
			for (pos.z = 0; pos.z < block_size; ++pos.z) {
				for (pos.x = 0; pos.x < block_size; ++pos.x) {
					for (pos.y = 0; pos.y < block_size; ++pos.y) {
						buffer.set_voxel(rng.rand() % 65536, pos, 0);
					}
				}
			}
		}
	};

	const Vector3i pos_a(0, 0, 0);
	const Vector3i pos_b(1, 0, 0);
	const Vector3i pos_c(2, 0, 0);

	// The first block starts small (uniform), so saving noise over it later makes it grow
	VoxelBuffer block_a(VoxelBuffer::ALLOCATOR_DEFAULT);
	L::make_noise_block(block_a, 1);
	block_a.clear_channel(0, 5);
	VoxelBuffer block_b(VoxelBuffer::ALLOCATOR_DEFAULT);
	L::make_noise_block(block_b, 2);
	VoxelBuffer block_c(VoxelBuffer::ALLOCATOR_DEFAULT);
	L::make_noise_block(block_c, 3);

	{
		RegionFile region_file;
		RegionFormat region_format = region_file.get_format();
		region_format.block_size_po2 = block_size_po2;
		for (unsigned int channel_index = 0; channel_index < VoxelBuffer::MAX_CHANNELS; ++channel_index) {
			region_format.channel_depths[channel_index] = block_a.get_channel_depth(channel_index);
		}
		ZN_TEST_ASSERT(region_file.set_format(region_format));
		ZN_TEST_ASSERT(region_file.open(region_file_path, true) == OK);
		ZN_TEST_ASSERT(region_file.save_block(pos_a, block_a, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.save_block(pos_b, block_b, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.save_block(pos_c, block_c, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.close() == OK);
	}

	// Cut the file in the middle of the last block
	{
		Error err;
		Ref<FileAccess> f = zylann::godot::open_file(region_file_path, FileAccess::READ, err);
		ZN_TEST_ASSERT(err == OK && f.is_valid());
		StdVector<uint8_t> bytes;
		bytes.resize(f->get_length());
		ZN_TEST_ASSERT(zylann::godot::get_buffer(**f, to_span(bytes)) == bytes.size());
		f.unref();

		const size_t block_bytes = Vector3iUtil::get_volume_u64(block_a.get_size()) * sizeof(uint16_t);
		ZN_TEST_ASSERT(bytes.size() > block_bytes);
		bytes.resize(bytes.size() - block_bytes / 2);

		f = zylann::godot::open_file(region_file_path, FileAccess::WRITE, err);
		ZN_TEST_ASSERT(err == OK && f.is_valid());
		zylann::godot::store_buffer(**f, to_span_const(bytes));
		f.unref();
	}

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.open(region_file_path, false) == OK);

		// Intact blocks still load
		VoxelBuffer loaded(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(region_file.load_block(pos_a, loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(block_a));

		// The truncated block fails
		ZN_TEST_ASSERT(region_file.load_block(pos_c, loaded) != OK);

		// Growing the first block writes it to new sectors without moving the others, so it works even though the
		// file is truncated, and intact blocks stay readable
		VoxelBuffer bigger(VoxelBuffer::ALLOCATOR_DEFAULT);
		L::make_noise_block(bigger, 4);
		ZN_TEST_ASSERT(region_file.save_block(pos_a, bigger, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.load_block(pos_a, loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(bigger));
		ZN_TEST_ASSERT(region_file.load_block(pos_b, loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(block_b));
	}
}

namespace {

void make_noise_block(VoxelBuffer &buffer, int block_size, uint64_t seed) {
	RandomPCG rng;
	rng.seed(seed);
	buffer.create(Vector3iUtil::create(block_size));
	buffer.set_channel_depth(0, VoxelBuffer::DEPTH_16_BIT);
	Vector3i pos;
	for (pos.z = 0; pos.z < block_size; ++pos.z) {
		for (pos.x = 0; pos.x < block_size; ++pos.x) {
			for (pos.y = 0; pos.y < block_size; ++pos.y) {
				buffer.set_voxel(rng.rand() % 65536, pos, 0);
			}
		}
	}
}

RegionFormat make_region_format(RegionFile &region_file, int block_size_po2, const VoxelBuffer &model) {
	RegionFormat region_format = region_file.get_format();
	region_format.block_size_po2 = block_size_po2;
	for (unsigned int channel_index = 0; channel_index < VoxelBuffer::MAX_CHANNELS; ++channel_index) {
		region_format.channel_depths[channel_index] = model.get_channel_depth(channel_index);
	}
	return region_format;
}

StdVector<uint8_t> read_file_bytes(const String &path) {
	Error err;
	Ref<FileAccess> f = zylann::godot::open_file(path, FileAccess::READ, err);
	ZN_TEST_ASSERT(err == OK && f.is_valid());
	StdVector<uint8_t> bytes;
	bytes.resize(f->get_length());
	ZN_TEST_ASSERT(zylann::godot::get_buffer(**f, to_span(bytes)) == bytes.size());
	return bytes;
}

void write_file_bytes(const String &path, const StdVector<uint8_t> &bytes) {
	Error err;
	Ref<FileAccess> f = zylann::godot::open_file(path, FileAccess::WRITE, err);
	ZN_TEST_ASSERT(err == OK && f.is_valid());
	zylann::godot::store_buffer(**f, to_span_const(bytes));
}

// Offset of the first block entry in a region file header without palette
constexpr unsigned int BLOCK_TABLE_OFFSET = 4 + 1 + 15;
constexpr unsigned int VERSION_OFFSET = 4;

uint32_t read_u32_le(const StdVector<uint8_t> &bytes, size_t offset) {
	return uint32_t(bytes[offset]) | (uint32_t(bytes[offset + 1]) << 8) | (uint32_t(bytes[offset + 2]) << 16) |
			(uint32_t(bytes[offset + 3]) << 24);
}

} // namespace

void test_region_file_free_sectors() {
	// Growing a block must not move other blocks, and the sectors it frees must be reused by later writes.
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	const String path = test_dir.get_path().path_join("test_region_file_free_sectors.vxr");

	VoxelBuffer small_block(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(small_block, block_size, 1);
	small_block.clear_channel(0, 5);
	VoxelBuffer big_b(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(big_b, block_size, 2);
	VoxelBuffer big_c(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(big_c, block_size, 3);
	VoxelBuffer big_a(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(big_a, block_size, 4);

	const Vector3i pos_a(0, 0, 0);
	const Vector3i pos_b(1, 0, 0);
	const Vector3i pos_c(2, 0, 0);
	const Vector3i pos_d(3, 0, 0);
	const unsigned int index_b = Vector3iUtil::get_zxy_index(pos_b, Vector3i(16, 16, 16));
	const unsigned int index_c = Vector3iUtil::get_zxy_index(pos_c, Vector3i(16, 16, 16));

	const CompressedData::Compression comp = CompressedData::COMPRESSION_NONE;

	RegionFile region_file;
	ZN_TEST_ASSERT(region_file.set_format(make_region_format(region_file, block_size_po2, small_block)));
	ZN_TEST_ASSERT(region_file.open(path, true) == OK);
	ZN_TEST_ASSERT(region_file.save_block(pos_a, small_block, comp) == OK);
	ZN_TEST_ASSERT(region_file.save_block(pos_b, big_b, comp) == OK);
	ZN_TEST_ASSERT(region_file.save_block(pos_c, big_c, comp) == OK);
	region_file.flush();

	const StdVector<uint8_t> bytes_before = read_file_bytes(path);
	const uint32_t entry_b_before = read_u32_le(bytes_before, BLOCK_TABLE_OFFSET + index_b * 4);
	const uint32_t entry_c_before = read_u32_le(bytes_before, BLOCK_TABLE_OFFSET + index_c * 4);

	// Grow A: it moves to the end, B and C stay where they are
	ZN_TEST_ASSERT(region_file.save_block(pos_a, big_a, comp) == OK);
	region_file.flush();
	const StdVector<uint8_t> bytes_after_grow = read_file_bytes(path);
	ZN_TEST_ASSERT(bytes_after_grow[VERSION_OFFSET] == 4);
	ZN_TEST_ASSERT(read_u32_le(bytes_after_grow, BLOCK_TABLE_OFFSET + index_b * 4) == entry_b_before);
	ZN_TEST_ASSERT(read_u32_le(bytes_after_grow, BLOCK_TABLE_OFFSET + index_c * 4) == entry_c_before);
	ZN_TEST_ASSERT(bytes_after_grow.size() > bytes_before.size());

	// A small block fits in the sector A left at the start: the file doesn't grow
	ZN_TEST_ASSERT(region_file.save_block(pos_d, small_block, comp) == OK);
	region_file.flush();
	const StdVector<uint8_t> bytes_after_reuse = read_file_bytes(path);
	ZN_TEST_ASSERT(bytes_after_reuse.size() == bytes_after_grow.size());

	// Rewriting the same block many times doesn't make the file grow without bound
	for (unsigned int i = 0; i < 20; ++i) {
		ZN_TEST_ASSERT(region_file.save_block(pos_b, i % 2 == 0 ? big_c : big_b, comp) == OK);
	}
	ZN_TEST_ASSERT(region_file.save_block(pos_b, big_b, comp) == OK);
	region_file.flush();
	const StdVector<uint8_t> bytes_after_rewrites = read_file_bytes(path);
	ZN_TEST_ASSERT(
			bytes_after_rewrites.size() <=
			bytes_after_reuse.size() + 2 * (bytes_after_grow.size() - bytes_before.size())
	);

	ZN_TEST_ASSERT(region_file.close() == OK);

	// Everything reads back after reopening
	ZN_TEST_ASSERT(region_file.open(path, false) == OK);
	VoxelBuffer loaded(VoxelBuffer::ALLOCATOR_DEFAULT);
	ZN_TEST_ASSERT(region_file.load_block(pos_a, loaded) == OK);
	ZN_TEST_ASSERT(loaded.equals(big_a));
	ZN_TEST_ASSERT(region_file.load_block(pos_b, loaded) == OK);
	ZN_TEST_ASSERT(loaded.equals(big_b));
	ZN_TEST_ASSERT(region_file.load_block(pos_c, loaded) == OK);
	ZN_TEST_ASSERT(loaded.equals(big_c));
	ZN_TEST_ASSERT(region_file.load_block(pos_d, loaded) == OK);
	ZN_TEST_ASSERT(loaded.equals(small_block));
	ZN_TEST_ASSERT(region_file.close() == OK);
}

void test_region_file_v3_compatibility() {
	// Version 3 files are read as they are, and only marked version 4 when written to.
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	const String path = test_dir.get_path().path_join("test_region_file_v3.vxr");

	VoxelBuffer block_a(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(block_a, block_size, 1);
	VoxelBuffer block_b(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(block_b, block_size, 2);

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.set_format(make_region_format(region_file, block_size_po2, block_a)));
		ZN_TEST_ASSERT(region_file.open(path, true) == OK);
		ZN_TEST_ASSERT(region_file.save_block(Vector3i(0, 0, 0), block_a, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.close() == OK);
	}

	// Blocks written one after the other are packed, so this is also a valid version 3 file
	StdVector<uint8_t> bytes = read_file_bytes(path);
	ZN_TEST_ASSERT(bytes[VERSION_OFFSET] == 4);
	bytes[VERSION_OFFSET] = 3;
	write_file_bytes(path, bytes);

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.open(path, false) == OK);
		VoxelBuffer loaded(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(region_file.load_block(Vector3i(0, 0, 0), loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(block_a));
		ZN_TEST_ASSERT(region_file.close() == OK);
	}
	// Reading doesn't change the version
	ZN_TEST_ASSERT(read_file_bytes(path)[VERSION_OFFSET] == 3);

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.open(path, false) == OK);
		ZN_TEST_ASSERT(region_file.save_block(Vector3i(1, 0, 0), block_b, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.close() == OK);
	}
	// Writing does
	ZN_TEST_ASSERT(read_file_bytes(path)[VERSION_OFFSET] == 4);

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.open(path, false) == OK);
		VoxelBuffer loaded(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(region_file.load_block(Vector3i(0, 0, 0), loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(block_a));
		ZN_TEST_ASSERT(region_file.load_block(Vector3i(1, 0, 0), loaded) == OK);
		ZN_TEST_ASSERT(loaded.equals(block_b));
		ZN_TEST_ASSERT(region_file.close() == OK);
	}

	// Unknown versions are refused
	bytes = read_file_bytes(path);
	bytes[VERSION_OFFSET] = 5;
	write_file_bytes(path, bytes);
	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.open(path, false) != OK);
	}
}

void test_region_file_overlapping_blocks() {
	// A header where two blocks share sectors can still be read, but writing is refused, since it could overwrite
	// the other block.
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	const String path = test_dir.get_path().path_join("test_region_file_overlap.vxr");

	VoxelBuffer block_a(VoxelBuffer::ALLOCATOR_DEFAULT);
	make_noise_block(block_a, block_size, 1);

	{
		RegionFile region_file;
		ZN_TEST_ASSERT(region_file.set_format(make_region_format(region_file, block_size_po2, block_a)));
		ZN_TEST_ASSERT(region_file.open(path, true) == OK);
		ZN_TEST_ASSERT(region_file.save_block(Vector3i(0, 0, 0), block_a, CompressedData::COMPRESSION_NONE) == OK);
		ZN_TEST_ASSERT(region_file.close() == OK);
	}

	// Make block (1,0,0) point at the same sectors as block (0,0,0)
	StdVector<uint8_t> bytes = read_file_bytes(path);
	const unsigned int index_b = Vector3iUtil::get_zxy_index(Vector3i(1, 0, 0), Vector3i(16, 16, 16));
	for (unsigned int i = 0; i < 4; ++i) {
		bytes[BLOCK_TABLE_OFFSET + index_b * 4 + i] = bytes[BLOCK_TABLE_OFFSET + i];
	}
	write_file_bytes(path, bytes);

	RegionFile region_file;
	ZN_TEST_ASSERT(region_file.open(path, false) == OK);
	VoxelBuffer loaded(VoxelBuffer::ALLOCATOR_DEFAULT);
	ZN_TEST_ASSERT(region_file.load_block(Vector3i(1, 0, 0), loaded) == OK);
	ZN_TEST_ASSERT(loaded.equals(block_a));
	ZN_TEST_ASSERT(region_file.save_block(Vector3i(2, 0, 0), block_a, CompressedData::COMPRESSION_NONE) != OK);
	ZN_TEST_ASSERT(region_file.close() == OK);
}

// Test based on an issue from `I am the Carl` on Discord. It should only not crash or cause errors.
void test_voxel_stream_region_files() {
	const int block_size_po2 = 4;
	const int block_size = 1 << block_size_po2;

	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());

	Ref<VoxelStreamRegionFiles> stream;
	stream.instantiate();
	stream->set_block_size_po2(block_size_po2);
	stream->set_directory(test_dir.get_path());

	RandomPCG rng;

	for (int cycle = 0; cycle < 1000; ++cycle) {
		VoxelBuffer buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
		buffer.create(block_size, block_size, block_size);

		// Make a block with enough data to take some significant space even if compressed
		for (int z = 0; z < buffer.get_size().z; ++z) {
			for (int x = 0; x < buffer.get_size().x; ++x) {
				for (int y = 0; y < buffer.get_size().y; ++y) {
					buffer.set_voxel(rng.rand() % 256, x, y, z, 0);
				}
			}
		}

		// Dividing coordinate so it saves multiple times the same block. That should not crash.
		VoxelStream::VoxelQueryData q{ buffer, Vector3(cycle / 16, 0, 0), 0, VoxelStream::RESULT_ERROR };
		stream->save_voxel_block(q);
	}
}

void test_voxel_stream_region_files_lods() {
	const uint32_t block_size_po2 = 4;
	const uint32_t block_size = 1 << block_size_po2;
	const uint8_t lod_count = 3;
	const uint32_t cycles = 1000;
	const Vector3i center_blocks = Vector3i();
	const uint32_t radius_blocks = 8;
	const uint32_t seed = 131183;

	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());

	Ref<VoxelStreamRegionFiles> stream;
	stream.instantiate();
	stream->set_block_size_po2(block_size_po2);
	stream->set_directory(test_dir.get_path());

	struct L {
		static int randi(RandomPCG &rng, const int min, const int max) {
			return min + static_cast<int>(rng.rand() % (max - min));
		}
		static Vector3i get_random_position(RandomPCG &rng, const Vector3i center, const uint32_t radius) {
			return Vector3i(
					randi(rng, center.x - radius, center.x + radius),
					randi(rng, center.y - radius, center.y + radius),
					randi(rng, center.z - radius, center.z + radius)
			);
		}
		static void generate_block(RandomPCG &rng, VoxelBuffer &buffer, uint32_t index) {
			// Make a block with enough data to take some significant space even if compressed
			for (int z = 0; z < buffer.get_size().z; ++z) {
				for (int x = 0; x < buffer.get_size().x; ++x) {
					for (int y = 0; y < buffer.get_size().y; ++y) {
						buffer.set_voxel(rng.rand() % 10000, x, y, z, 0);
						// buffer.set_voxel((x + y + z + index) % 10000, x, y, z, 0);
					}
				}
			}
		}
	};

	struct SavedBlock {
		VoxelBuffer voxels;
		Vector3i pos;
		uint8_t lod;
		bool overwritten = false;
	};

	StdVector<SavedBlock> saved_blocks;

	{
		RandomPCG rng;
		rng.seed(seed);

		uint32_t index = 0;
		for (uint8_t lod_index = 0; lod_index < lod_count; ++lod_index) {
			for (uint32_t cycle = 0; cycle < cycles; ++cycle) {
				VoxelBuffer buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
				buffer.create(block_size, block_size, block_size);
				L::generate_block(rng, buffer, index);

				const Vector3i block_pos = L::get_random_position(rng, center_blocks, radius_blocks);

				VoxelStream::VoxelQueryData q{ buffer, block_pos, lod_index, VoxelStream::RESULT_ERROR };
				stream->save_voxel_block(q);

				for (SavedBlock &b : saved_blocks) {
					if (b.overwritten) {
						continue;
					}
					if (b.lod == lod_index && b.pos == block_pos) {
						b.overwritten = true;
						break;
					}
				}

				saved_blocks.push_back({ std::move(buffer), block_pos, lod_index, false });
				index += 1;
			}
		}
	}
	{
		for (uint32_t index = 0; index < saved_blocks.size(); ++index) {
			const SavedBlock &expected_block = saved_blocks[index];
			if (expected_block.overwritten) {
				continue;
			}

			VoxelBuffer found_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
			found_buffer.create(block_size, block_size, block_size);

			VoxelStream::VoxelQueryData q{
				found_buffer, expected_block.pos, expected_block.lod, VoxelStream::RESULT_ERROR
			};
			stream->load_voxel_block(q);

			ZN_TEST_ASSERT(q.result == VoxelStream::RESULT_BLOCK_FOUND);
			if (!q.voxel_buffer.equals(expected_block.voxels)) {
				for (unsigned int i = 0; i < saved_blocks.size(); ++i) {
					if (i == index) {
						continue;
					}
					const SavedBlock &b = saved_blocks[i];
					if (b.voxels.equals(q.voxel_buffer)) {
						ZN_PRINT_VERBOSE(
								format("Loaded block #{} at {} lod {} found unequal, but is equal to #{} at {} lod {} "
									   "overwritten: {}",
									   index,
									   expected_block.pos,
									   static_cast<int>(expected_block.lod),
									   i,
									   b.pos,
									   static_cast<int>(b.lod),
									   b.overwritten)
						);
					}
				}
				print_channel_as_ascii(q.voxel_buffer, 0, 4);
			}

			ZN_TEST_ASSERT(q.voxel_buffer.equals(expected_block.voxels));
		}
	}
}

} // namespace zylann::voxel::tests
