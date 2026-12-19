#include "test_block_serializer.h"
#include "../../storage/metadata/voxel_metadata_variant.h"
#include "../../storage/voxel_buffer_gd.h"
#include "../../streams/compressed_data.h"
#include "../../streams/voxel_block_serializer.h"
#include "../../streams/voxel_block_serializer_gd.h"
#include "../../util/godot/classes/stream_peer_buffer.h"
#include "../../util/godot/core/variant.h"
#include "../../util/io/serialization.h"
#include "../../util/testing/test_macros.h"

namespace zylann::voxel::tests {

void test_block_serializer_uncompressed() {
	// Create an example buffer
	const Vector3i block_size(8, 9, 10);
	VoxelBuffer voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	voxel_buffer.create(block_size);
	voxel_buffer.fill_area(42, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 0);
	voxel_buffer.fill_area(43, Vector3i(2, 3, 4), Vector3i(6, 6, 6), 0);
	voxel_buffer.fill_area(44, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 1);

	// Serialize without compression wrapper
	BlockSerializer::SerializeResult result = BlockSerializer::serialize(voxel_buffer);
	ZN_TEST_ASSERT(result.success);
	StdVector<uint8_t> data = result.data;

	ZN_TEST_ASSERT(data.size() > 0);
	ZN_TEST_ASSERT(data[0] == BlockSerializer::BLOCK_FORMAT_VERSION);

	// Deserialize
	VoxelBuffer deserialized_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	ZN_TEST_ASSERT(BlockSerializer::deserialize(to_span_const(data), deserialized_voxel_buffer));

	// Must be equal
	ZN_TEST_ASSERT(voxel_buffer.equals(deserialized_voxel_buffer));
}

void test_block_serializer_compressed(const CompressedData::Compression compression_mode) {
	// Create an example buffer
	const Vector3i block_size(8, 9, 10);
	VoxelBuffer voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	voxel_buffer.create(block_size);
	voxel_buffer.fill_area(42, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 0);
	voxel_buffer.fill_area(43, Vector3i(2, 3, 4), Vector3i(6, 6, 6), 0);
	voxel_buffer.fill_area(44, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 1);

	{
		// Serialize
		const BlockSerializer::SerializeResult result =
				BlockSerializer::serialize_and_compress(voxel_buffer, compression_mode);
		ZN_TEST_ASSERT(result.success);
		StdVector<uint8_t> data = result.data;

		ZN_TEST_ASSERT(data.size() > 0);

		// Deserialize
		VoxelBuffer deserialized_voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
		ZN_TEST_ASSERT(BlockSerializer::decompress_and_deserialize(to_span_const(data), deserialized_voxel_buffer));

		// Must be equal
		ZN_TEST_ASSERT(voxel_buffer.equals(deserialized_voxel_buffer));
	}
}

// Builds a block in the v3 format by hand (see doc/source/specs/block_format_v3.md) and checks it can be loaded
void test_block_serializer_v3_migration(const bool with_metadata) {
	const Vector3i block_size(2, 2, 2);
	const unsigned int volume = Vector3iUtil::get_volume_u64(block_size);

	StdVector<uint8_t> data;
	MemoryWriter w(data, ENDIANNESS_LITTLE_ENDIAN);
	w.store_8(3); // Version
	w.store_16(block_size.x);
	w.store_16(block_size.y);
	w.store_16(block_size.z);
	// Channel 0: uncompressed, 8-bit
	w.store_8(0x00);
	for (unsigned int i = 0; i < volume; ++i) {
		w.store_8(i + 1);
	}
	// Channel 1: uniform, 16-bit
	w.store_8(0x11);
	w.store_16(1234);
	// Other channels: uniform, 8-bit
	for (unsigned int i = 2; i < 8; ++i) {
		w.store_8(0x01);
		w.store_8(0);
	}

	const Variant block_meta = 42;
	const Variant voxel_meta = String("hello");
	const Vector3i voxel_meta_pos(1, 0, 1);

	if (with_metadata) {
		StdVector<uint8_t> meta;
		MemoryWriter mw(meta, ENDIANNESS_LITTLE_ENDIAN);
		{
			const size_t size = zylann::godot::get_variant_encoded_size(block_meta);
			const size_t prev = meta.size();
			meta.resize(prev + size);
			zylann::godot::encode_variant(block_meta, Span<uint8_t>(meta.data() + prev, size));
		}
		mw.store_16(voxel_meta_pos.x);
		mw.store_16(voxel_meta_pos.y);
		mw.store_16(voxel_meta_pos.z);
		{
			const size_t size = zylann::godot::get_variant_encoded_size(voxel_meta);
			const size_t prev = meta.size();
			meta.resize(prev + size);
			zylann::godot::encode_variant(voxel_meta, Span<uint8_t>(meta.data() + prev, size));
		}
		w.store_32(meta.size());
		for (const uint8_t b : meta) {
			w.store_8(b);
		}
	}

	w.store_32(0x900df00d); // Epilogue

	VoxelBuffer vb(VoxelBuffer::ALLOCATOR_DEFAULT);
	ZN_TEST_ASSERT(BlockSerializer::deserialize(to_span_const(data), vb));

	ZN_TEST_ASSERT(vb.get_size() == block_size);
	ZN_TEST_ASSERT(vb.get_voxel(Vector3i(0, 0, 0), 0) == 1);
	ZN_TEST_ASSERT(vb.get_voxel(Vector3i(0, 1, 0), 0) == 2);
	ZN_TEST_ASSERT(vb.get_voxel(Vector3i(0, 0, 0), 1) == 1234);
	ZN_TEST_ASSERT(vb.get_channel_depth(1) == VoxelBuffer::DEPTH_16_BIT);

	if (with_metadata) {
		const VoxelMetadata &bm = vb.get_block_metadata();
		ZN_TEST_ASSERT(bm.get_type() == godot::METADATA_TYPE_VARIANT);
		const godot::VoxelMetadataVariant &bmv = static_cast<const godot::VoxelMetadataVariant &>(bm.get_custom());
		ZN_TEST_ASSERT(bmv.data == block_meta);

		const VoxelMetadata *vm = vb.get_voxel_metadata(voxel_meta_pos);
		ZN_TEST_ASSERT(vm != nullptr);
		ZN_TEST_ASSERT(vm->get_type() == godot::METADATA_TYPE_VARIANT);
		const godot::VoxelMetadataVariant &vmv = static_cast<const godot::VoxelMetadataVariant &>(vm->get_custom());
		ZN_TEST_ASSERT(vmv.data == voxel_meta);
	}
}

void test_block_serializer() {
	test_block_serializer_uncompressed();
	test_block_serializer_compressed(CompressedData::COMPRESSION_NONE);
	test_block_serializer_compressed(CompressedData::COMPRESSION_LZ4);
	test_block_serializer_compressed(CompressedData::COMPRESSION_ZSTD);
	test_block_serializer_v3_migration(false);
	test_block_serializer_v3_migration(true);
}

void test_block_serializer_stream_peer() {
	// Create an example buffer
	const Vector3i block_size(8, 9, 10);
	Ref<godot::VoxelBuffer> voxel_buffer;
	voxel_buffer.instantiate();
	voxel_buffer->create(block_size.x, block_size.y, block_size.z);
	voxel_buffer->fill_area(42, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 0);
	voxel_buffer->fill_area(43, Vector3i(2, 3, 4), Vector3i(6, 6, 6), 0);
	voxel_buffer->fill_area(44, Vector3i(1, 2, 3), Vector3i(5, 5, 5), 1);

	Ref<StreamPeerBuffer> peer;
	peer.instantiate();
	// peer->clear();

	const int64_t size = godot::VoxelBlockSerializer::serialize_to_stream_peer(
			peer, voxel_buffer, godot::VoxelBlockSerializer::COMPRESSION_LZ4
	);

	PackedByteArray data_array = peer->get_data_array();

	// Client

	Ref<godot::VoxelBuffer> voxel_buffer2;
	voxel_buffer2.instantiate();

	Ref<StreamPeerBuffer> peer2;
	peer2.instantiate();
	peer2->set_data_array(data_array);

	godot::VoxelBlockSerializer::deserialize_from_stream_peer(peer2, voxel_buffer2, size, true);

	ZN_TEST_ASSERT(voxel_buffer2->get_buffer().equals(voxel_buffer->get_buffer()));
}

void test_block_serializer_invalid_metadata_position() {
	// A metadata entry with an out-of-range position must be skipped along with its value, so the entries after it
	// are still read correctly.
	VoxelBuffer voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	voxel_buffer.create(Vector3i(8, 8, 8));
	const Vector3i bad_pos(1, 2, 3);
	const Vector3i good_pos(4, 5, 6);
	const uint64_t good_value = 0x1122334455667788ull;
	voxel_buffer.get_or_create_voxel_metadata(bad_pos)->set_u64(42);
	voxel_buffer.get_or_create_voxel_metadata(good_pos)->set_u64(good_value);

	BlockSerializer::SerializeResult result = BlockSerializer::serialize(voxel_buffer);
	ZN_TEST_ASSERT(result.success);
	StdVector<uint8_t> data = result.data;

	// Find the first entry's position (3 little-endian uint16) and move it out of the buffer's bounds
	const uint8_t pattern[6] = { 1, 0, 2, 0, 3, 0 };
	size_t found_index = data.size();
	for (size_t i = 0; i + 6 <= data.size(); ++i) {
		if (memcmp(data.data() + i, pattern, 6) == 0) {
			found_index = i;
			break;
		}
	}
	ZN_TEST_ASSERT(found_index != data.size());
	data[found_index] = 200;

	VoxelBuffer deserialized(VoxelBuffer::ALLOCATOR_DEFAULT);
	ZN_TEST_ASSERT(BlockSerializer::deserialize(to_span_const(data), deserialized));
	ZN_TEST_ASSERT(deserialized.get_voxel_metadata(bad_pos) == nullptr);
	const VoxelMetadata *good_meta = deserialized.get_voxel_metadata(good_pos);
	ZN_TEST_ASSERT(good_meta != nullptr);
	ZN_TEST_ASSERT(good_meta->get_type() == VoxelMetadata::TYPE_U64);
	ZN_TEST_ASSERT(good_meta->get_u64() == good_value);
}

void test_block_serializer_corrupt_input() {
	// Truncated or corrupt input must be rejected without reading out of bounds or crashing.
	VoxelBuffer voxel_buffer(VoxelBuffer::ALLOCATOR_DEFAULT);
	voxel_buffer.create(Vector3i(3, 3, 3));
	voxel_buffer.set_voxel(7, Vector3i(1, 1, 1), 0);
	voxel_buffer.set_voxel(9, Vector3i(2, 1, 0), 1);
	voxel_buffer.get_or_create_voxel_metadata(Vector3i(1, 2, 0))->set_u64(1234);

	BlockSerializer::SerializeResult result = BlockSerializer::serialize(voxel_buffer);
	ZN_TEST_ASSERT(result.success);
	const StdVector<uint8_t> data = result.data;
	ZN_TEST_ASSERT(data.size() > 4);

	// Every truncation, with the trailing magic put back so the parser goes past that first check
	// Only one truncation is valid: the one that removes exactly the optional metadata section.
	const uint8_t *magic = data.data() + data.size() - 4;
	unsigned int accepted_count = 0;
	for (size_t len = 0; len + 4 < data.size(); ++len) {
		StdVector<uint8_t> truncated(data.begin(), data.begin() + len);
		truncated.insert(truncated.end(), magic, magic + 4);
		VoxelBuffer out(VoxelBuffer::ALLOCATOR_DEFAULT);
		if (BlockSerializer::deserialize(to_span_const(truncated), out)) {
			++accepted_count;
			ZN_TEST_ASSERT(out.get_size() == voxel_buffer.get_size());
			ZN_TEST_ASSERT(out.get_voxel_metadata(Vector3i(1, 2, 0)) == nullptr);
		}
	}
	ZN_TEST_ASSERT(accepted_count <= 1);

	// Compressed data that is empty, or claims an absurd decompressed size
	{
		StdVector<uint8_t> out;
		ZN_TEST_ASSERT(CompressedData::decompress(Span<const uint8_t>(), out) == false);

		const uint8_t lz4_header[] = { CompressedData::COMPRESSION_LZ4, 0xff, 0xff, 0xff, 0x7f, 0, 0, 0 };
		ZN_TEST_ASSERT(CompressedData::decompress(Span<const uint8_t>(lz4_header, sizeof(lz4_header)), out) == false);

		const uint8_t lz4_truncated[] = { CompressedData::COMPRESSION_LZ4, 0x10 };
		ZN_TEST_ASSERT(
				CompressedData::decompress(Span<const uint8_t>(lz4_truncated, sizeof(lz4_truncated)), out) == false
		);
	}

	// A reader past its end reports an error instead of reading out of bounds
	{
		const uint8_t bytes[] = { 1, 2, 3 };
		MemoryReader mr(Span<const uint8_t>(bytes, sizeof(bytes)), ENDIANNESS_LITTLE_ENDIAN);
		ZN_TEST_ASSERT(mr.get_16() == 0x0201);
		ZN_TEST_ASSERT(mr.has_error() == false);
		ZN_TEST_ASSERT(mr.get_32() == 0);
		ZN_TEST_ASSERT(mr.has_error());
		ZN_TEST_ASSERT(mr.get_remaining_size() == 0);
	}
}

} // namespace zylann::voxel::tests
