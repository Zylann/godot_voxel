#ifndef ZN_GODOT_STREAM_PEER_H
#define ZN_GODOT_STREAM_PEER_H

#if defined(ZN_GODOT)
#include <core/io/stream_peer.h>
#elif defined(ZN_GODOT_EXTENSION)
#include "../core/packed_arrays.h"
#include <godot_cpp/classes/stream_peer.hpp>
using namespace godot;
#endif

#include "../../containers/span.h"

namespace zylann::godot {

inline void stream_peer_put_data(StreamPeer &peer, Span<const uint8_t> src) {
#if defined(ZN_GODOT)
	peer.put_data(src.data(), src.size());
#elif defined(ZN_GODOT_EXTENSION)
	PackedByteArray bytes;
	copy_to(bytes, src);
	peer.put_data(bytes);
#endif
}

inline Error stream_peer_get_data(StreamPeer &peer, Span<uint8_t> dst) {
#if defined(ZN_GODOT)
	return peer.get_data(dst.data(), dst.size());
#elif defined(ZN_GODOT_EXTENSION)
	const Array ret = peer.get_data(dst.size());
	ZN_ASSERT_RETURN_V(ret.size() == 2, ERR_BUG);
	const Error error_code = static_cast<Error>(static_cast<int64_t>(ret[0]));
	if (error_code != OK) {
		return error_code;
	}
	const PackedByteArray bytes = ret[1];
	if (int64_t(dst.size()) != bytes.size()) {
		// That's what Godot returns in core
		// https://github.com/godotengine/godot/blob/b729a56c899680fdc5093270d727c5c8f31479a9/core/io/stream_peer.cpp#L538
		return ERR_INVALID_PARAMETER;
	}
	copy_to(dst, bytes);
	return OK;
#endif
}

} // namespace zylann::godot

#endif // ZN_GODOT_STREAM_PEER_H
