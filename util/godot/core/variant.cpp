#include "variant.h"

#if defined(ZN_GODOT)
#include <core/io/marshalls.h>
#elif defined(ZN_GODOT_EXTENSION)
#include <godot_cpp/variant/utility_functions.hpp>
#endif

namespace zylann::godot {

size_t get_variant_encoded_size(const Variant &src) {
#if defined(ZN_GODOT)
	int len;
	const Error err = encode_variant(src, nullptr, len, false);
	ZN_ASSERT_RETURN_V_MSG(err == OK, 0, "Error when trying to encode Variant metadata.");
	return len;
#elif defined(ZN_GODOT_EXTENSION)
	// TODO Optimization: this is a waste. Godot would have to expose support for getting the size up-front.
	// but that likely won't happen soon given how niche that is
	::godot::PackedByteArray dst = ::godot::UtilityFunctions::var_to_bytes(src);
	return dst.size();
#endif
}

size_t encode_variant(const Variant &src, Span<uint8_t> dst) {
#if defined(ZN_GODOT)
	int written_length;
	const Error err = encode_variant(src, dst.data(), written_length, false);
	ZN_ASSERT_RETURN_V(err == OK, 0);
	return written_length;

#elif defined(ZN_GODOT_EXTENSION)
	// TODO Optimization: this is a waste. Godot would have to expose support for writing directly to a raw buffer.
	// but that likely won't happen soon given how niche that is
	::godot::PackedByteArray pba = ::godot::UtilityFunctions::var_to_bytes(src);

	const size_t written_length = pba.size();
	ZN_ASSERT_RETURN_V(written_length <= dst.size(), 0);

	const uint8_t *pba_data = pba.ptr();
	ZN_ASSERT_RETURN_V(pba_data != nullptr, 0);

	memcpy(dst.data(), pba_data, written_length);

	return pba.size();
#endif
}

bool decode_variant(Span<const uint8_t> src, Variant &dst, size_t &out_read_size) {
#if defined(ZN_GODOT)
	int read_length;
	const Error err = decode_variant(dst, src.data(), src.size(), &read_length, false);
	ZN_ASSERT_RETURN_V_MSG(err == OK, false, "Failed to deserialize Variant");
	out_read_size = read_length;
	return true;

#elif defined(ZN_GODOT_EXTENSION)
	// TODO Optimization: this is a waste. Godot would have to expose support for reading directly from a raw buffer.
	// but that likely won't happen soon given how niche that is
	::godot::PackedByteArray pba;
	pba.resize(src.size());
	uint8_t *pba_data = pba.ptrw();
	ZN_ASSERT_RETURN_V(pba_data != nullptr, false);
	memcpy(pba_data, src.data(), src.size());
	dst = ::godot::UtilityFunctions::bytes_to_var(pba);
	// `bytes_to_var` doesn't tell how many bytes were read. Callers decode several variants in a row from one buffer,
	// so reporting the whole remaining span would skip every following variant. Encoding is canonical when objects
	// are not allowed (which is the case here), so re-encoding the result gives the size that was consumed.
	// TODO Optimization: this is a waste too. A length prefix per item in a future format version would avoid it.
	const int64_t read_size = ::godot::UtilityFunctions::var_to_bytes(dst).size();
	ZN_ASSERT_RETURN_V_MSG(
			read_size > 0 && static_cast<size_t>(read_size) <= src.size(), false, "Failed to deserialize Variant"
	);
	out_read_size = read_size;
	return true;
#endif
}

} // namespace zylann::godot
