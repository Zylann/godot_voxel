#include "voxel_block_serializer_gd.h"
#include "../util/godot/classes/stream_peer.h"
#include "../util/godot/core/packed_arrays.h"
#include "voxel_block_serializer.h"

#ifdef ZN_GODOT
#include "../util/godot/core/class_db.h"
#endif

using namespace zylann::godot;

namespace zylann::voxel::godot {

const char *VoxelBlockSerializer::COMPRESSION_MODE_HINT_STRING = "None,LZ4,ZSTD";

VoxelBlockSerializer::Compression VoxelBlockSerializer::compression_to_gd(const CompressedData::Compression src) {
	switch (src) {
		case CompressedData::COMPRESSION_NONE:
			return COMPRESSION_NONE;
		case CompressedData::COMPRESSION_LZ4:
			return COMPRESSION_LZ4;
		case CompressedData::COMPRESSION_ZSTD:
			return COMPRESSION_ZSTD;
		default:
			ZN_PRINT_ERROR("Unknown compression mode");
			return COMPRESSION_NONE;
	}
}

CompressedData::Compression VoxelBlockSerializer::compression_from_gd(const Compression src) {
	switch (src) {
		case COMPRESSION_NONE:
			return CompressedData::COMPRESSION_NONE;
		case COMPRESSION_LZ4:
			return CompressedData::COMPRESSION_LZ4;
		case COMPRESSION_ZSTD:
			return CompressedData::COMPRESSION_ZSTD;
		default:
			ZN_PRINT_ERROR("Unknown compression mode");
			return CompressedData::COMPRESSION_NONE;
	}
}

int VoxelBlockSerializer::serialize_to_stream_peer(
		Ref<StreamPeer> peer,
		Ref<VoxelBuffer> voxel_buffer,
		const Compression compress_mode
) {
	ERR_FAIL_COND_V(voxel_buffer.is_null(), 0);
	ERR_FAIL_COND_V(peer.is_null(), 0);

	if (compress_mode != COMPRESSION_NONE) {
		BlockSerializer::SerializeResult res =
				BlockSerializer::serialize_and_compress(voxel_buffer->get_buffer(), compression_from_gd(compress_mode));
		ERR_FAIL_COND_V(!res.success, -1);
		stream_peer_put_data(**peer, to_span(res.data));
		return res.data.size();

	} else {
		BlockSerializer::SerializeResult res = BlockSerializer::serialize(voxel_buffer->get_buffer());
		ERR_FAIL_COND_V(!res.success, -1);
		stream_peer_put_data(**peer, to_span(res.data));
		return res.data.size();
	}
}

void VoxelBlockSerializer::deserialize_from_stream_peer(
		Ref<StreamPeer> peer,
		Ref<VoxelBuffer> voxel_buffer,
		const int64_t size,
		const bool decompress
) {
	ERR_FAIL_COND(voxel_buffer.is_null());
	ERR_FAIL_COND(peer.is_null());
	ERR_FAIL_COND(size <= 0);
	// The size may come from untrusted data (network), so don't allocate anything it asks for
	static constexpr int64_t MAX_SIZE = 1024 * 1024 * 1024;
	ERR_FAIL_COND_MSG(size > MAX_SIZE, "Size is too large");

	if (decompress) {
		StdVector<uint8_t> &compressed_data = BlockSerializer::get_tls_compressed_data();
		compressed_data.resize(size);
		const Error err = stream_peer_get_data(**peer, to_span(compressed_data));
		ERR_FAIL_COND(err != OK);
		const bool success =
				BlockSerializer::decompress_and_deserialize(to_span(compressed_data), voxel_buffer->get_buffer());
		ERR_FAIL_COND(!success);

	} else {
		StdVector<uint8_t> &data = BlockSerializer::get_tls_data();
		data.resize(size);
		const Error err = stream_peer_get_data(**peer, to_span(data));
		ERR_FAIL_COND(err != OK);
		const bool success = BlockSerializer::deserialize(to_span(data), voxel_buffer->get_buffer());
		ERR_FAIL_COND(!success);
	}
}

PackedByteArray VoxelBlockSerializer::serialize_to_byte_array(
		Ref<VoxelBuffer> voxel_buffer,
		const Compression compress_mode
) {
	ERR_FAIL_COND_V(voxel_buffer.is_null(), PackedByteArray());

	PackedByteArray bytes;
	if (compress_mode != COMPRESSION_NONE) {
		BlockSerializer::SerializeResult res =
				BlockSerializer::serialize_and_compress(voxel_buffer->get_buffer(), compression_from_gd(compress_mode));
		ERR_FAIL_COND_V(!res.success, PackedByteArray());
		copy_to(bytes, to_span(res.data));

	} else {
		BlockSerializer::SerializeResult res = BlockSerializer::serialize(voxel_buffer->get_buffer());
		ERR_FAIL_COND_V(!res.success, PackedByteArray());
		copy_to(bytes, to_span(res.data));
	}
	return bytes;
}

void VoxelBlockSerializer::deserialize_from_byte_array(
		PackedByteArray bytes,
		Ref<VoxelBuffer> voxel_buffer,
		bool decompress
) {
	ERR_FAIL_COND(voxel_buffer.is_null());
	ERR_FAIL_COND(bytes.size() == 0);

	Span<const uint8_t> bytes_span = Span<const uint8_t>(bytes.ptr(), bytes.size());

	if (decompress) {
		const bool success = BlockSerializer::decompress_and_deserialize(bytes_span, voxel_buffer->get_buffer());
		ERR_FAIL_COND(!success);

	} else {
		const bool success = BlockSerializer::deserialize(bytes_span, voxel_buffer->get_buffer());
		ERR_FAIL_COND(!success);
	}
}

void VoxelBlockSerializer::_bind_methods() {
	auto cname = VoxelBlockSerializer::get_class_static();

	// Reasons for using methods with StreamPeer:
	// - Convenience, if you do write to a peer already
	// - Avoiding an allocation. When serializing to a PackedByteArray, the Godot API incurs allocating that
	// temporary array every time.
	ClassDB::bind_static_method(
			cname,
			D_METHOD("serialize_to_stream_peer", "peer", "voxel_buffer", "compress"),
			&VoxelBlockSerializer::serialize_to_stream_peer
	);
	ClassDB::bind_static_method(
			cname,
			D_METHOD("deserialize_from_stream_peer", "peer", "voxel_buffer", "size", "decompress"),
			&VoxelBlockSerializer::deserialize_from_stream_peer
	);

	ClassDB::bind_static_method(
			cname,
			D_METHOD("serialize_to_byte_array", "voxel_buffer", "compress"),
			&VoxelBlockSerializer::serialize_to_byte_array
	);
	ClassDB::bind_static_method(
			cname,
			D_METHOD("deserialize_from_byte_array", "bytes", "voxel_buffer", "decompress"),
			&VoxelBlockSerializer::deserialize_from_byte_array
	);

	BIND_ENUM_CONSTANT(COMPRESSION_NONE);
	BIND_ENUM_CONSTANT(COMPRESSION_LZ4);
	BIND_ENUM_CONSTANT(COMPRESSION_ZSTD);
}

} // namespace zylann::voxel::godot
