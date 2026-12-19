#ifndef VOXEL_UTIL_SERIALIZATION_H
#define VOXEL_UTIL_SERIALIZATION_H

#include "../containers/span.h"
#include "../containers/std_vector.h"
#include <cstring>

namespace zylann {

enum Endianness { //
	ENDIANNESS_BIG_ENDIAN,
	ENDIANNESS_LITTLE_ENDIAN
};

inline Endianness get_platform_endianness() {
	// https://stackoverflow.com/questions/4181951/how-to-check-whether-a-system-is-big-endian-or-little-endian#4181991
	const int n = 1;
	if (*(char *)&n == 1) {
		return ENDIANNESS_LITTLE_ENDIAN;
	}
	return ENDIANNESS_BIG_ENDIAN;
	// TODO In C++20 we'll be able to use std::endian
}

template <typename Container_T>
struct MemoryWriterTemplate {
	Container_T &data;
	// Using network-order by default
	// TODO Apparently big-endian is dead
	// I chose it originally to match "network byte order",
	// but as I read comments about it there seem to be no reason to continue using it. Needs a version increment.
	Endianness endianness = ENDIANNESS_BIG_ENDIAN;

	MemoryWriterTemplate(Container_T &p_data, Endianness p_endianness) : data(p_data), endianness(p_endianness) {}

	inline void store_8(uint8_t v) {
		data.push_back(v);
	}

	inline void store_16(uint16_t v) {
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			data.push_back(v >> 8);
			data.push_back(v & 0xff);
		} else {
			data.push_back(v & 0xff);
			data.push_back(v >> 8);
		}
	}

	inline void store_32(uint32_t v) {
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			data.push_back(v >> 24);
			data.push_back(v >> 16);
			data.push_back(v >> 8);
			data.push_back(v & 0xff);
		} else {
			data.push_back(v & 0xff);
			data.push_back(v >> 8);
			data.push_back(v >> 16);
			data.push_back(v >> 24);
		}
	}

	inline void store_64(uint64_t v) {
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			data.push_back(v >> 56);
			data.push_back(v >> 48);
			data.push_back(v >> 40);
			data.push_back(v >> 32);
			data.push_back(v >> 24);
			data.push_back(v >> 16);
			data.push_back(v >> 8);
			data.push_back(v & 0xff);
		} else {
			data.push_back(v & 0xff);
			data.push_back(v >> 8);
			data.push_back(v >> 16);
			data.push_back(v >> 24);
			data.push_back(v >> 32);
			data.push_back(v >> 40);
			data.push_back(v >> 48);
			data.push_back(v >> 56);
		}
	}

	inline void store_float(float v) {
		union M {
			uint32_t i;
			float f;
		} m;
		m.f = v;
		store_32(m.i);
	}

	inline void store_buffer(Span<const uint8_t> p_data) {
		const size_t begin = data.size();
		data.resize(data.size() + p_data.size());
		memcpy(&data[begin], p_data.data(), p_data.size());
	}
};

// Default
typedef MemoryWriterTemplate<StdVector<uint8_t>> MemoryWriter;

struct ByteSpanWithPosition {
	Span<uint8_t> data;
	size_t pos = 0;

	ByteSpanWithPosition(Span<uint8_t> p_data, size_t initial_pos) : data(p_data), pos(initial_pos) {}

	inline void push_back(uint8_t v) {
#ifdef DEBUG_ENABLED
		ZN_ASSERT(pos != data.size());
#endif
		data[pos++] = v;
	}

	inline size_t size() const {
		return pos;
	}

	inline void resize(size_t new_size) {
		ZN_ASSERT(new_size <= data.size());
		pos = new_size;
	}

	inline uint8_t &operator[](size_t i) {
		return data[i];
	}
};

typedef MemoryWriterTemplate<ByteSpanWithPosition> MemoryWriterExistingBuffer;

// Reads values from a byte span. Reads are bounds-checked in every build: a read past the end returns 0 and sets a
// sticky error flag, which callers parsing untrusted data (saves, network) should test with `has_error()`.
struct MemoryReader {
	Span<const uint8_t> data;
	size_t pos = 0;
	// Using network-order by default
	Endianness endianness = ENDIANNESS_BIG_ENDIAN;
	// Set when a read went past the end of `data`. Never reset by reads.
	bool error = false;

	MemoryReader(Span<const uint8_t> p_data, Endianness p_endianness) : data(p_data), endianness(p_endianness) {}

	inline bool has_error() const {
		return error;
	}

	// Remaining bytes that can be read. 0 if `pos` was moved past the end.
	inline size_t get_remaining_size() const {
		return pos < data.size() ? data.size() - pos : 0;
	}

	// Returns true if `count` bytes can be read. Otherwise, sets the error flag and moves to the end.
	inline bool check_read(size_t count) {
		if (pos > data.size() || data.size() - pos < count) {
			error = true;
			pos = data.size();
			return false;
		}
		return true;
	}

	inline uint8_t get_8() {
		if (!check_read(sizeof(uint8_t))) {
			return 0;
		}
		return data[pos++];
	}

	inline uint16_t get_16() {
		if (!check_read(sizeof(uint16_t))) {
			return 0;
		}
		uint16_t v;
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			v = (static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1];
		} else {
			v = (static_cast<uint16_t>(data[pos]) | static_cast<uint16_t>(data[pos + 1]) << 8);
		}
		pos += sizeof(uint16_t);
		return v;
	}

	inline uint32_t get_32() {
		if (!check_read(sizeof(uint32_t))) {
			return 0;
		}
		uint32_t v;
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			v = //
					(static_cast<uint32_t>(data[pos]) << 24) | //
					(static_cast<uint32_t>(data[pos + 1]) << 16) | //
					(static_cast<uint32_t>(data[pos + 2]) << 8) | data[pos + 3];
		} else {
			v = //
					static_cast<uint32_t>(data[pos]) | //
					(static_cast<uint32_t>(data[pos + 1]) << 8) | //
					(static_cast<uint32_t>(data[pos + 2]) << 16) | (static_cast<uint32_t>(data[pos + 3]) << 24);
		}
		pos += sizeof(uint32_t);
		return v;
	}

	inline uint64_t get_64() {
		if (!check_read(sizeof(uint64_t))) {
			return 0;
		}
		uint64_t v;
		if (endianness == ENDIANNESS_BIG_ENDIAN) {
			v = //
					(static_cast<uint64_t>(data[pos]) << 56) | //
					(static_cast<uint64_t>(data[pos + 1]) << 48) | //
					(static_cast<uint64_t>(data[pos + 2]) << 40) | //
					(static_cast<uint64_t>(data[pos + 3]) << 32) | //
					(static_cast<uint64_t>(data[pos + 4]) << 24) | //
					(static_cast<uint64_t>(data[pos + 5]) << 16) | //
					(static_cast<uint64_t>(data[pos + 6]) << 8) | //
					data[pos + 7];
		} else {
			v = //
					static_cast<uint64_t>(data[pos]) | //
					(static_cast<uint64_t>(data[pos + 1]) << 8) | //
					(static_cast<uint64_t>(data[pos + 2]) << 16) | //
					(static_cast<uint64_t>(data[pos + 3]) << 24) | //
					(static_cast<uint64_t>(data[pos + 4]) << 32) | //
					(static_cast<uint64_t>(data[pos + 5]) << 40) | //
					(static_cast<uint64_t>(data[pos + 6]) << 48) | //
					(static_cast<uint64_t>(data[pos + 7]) << 56);
		}
		pos += sizeof(uint64_t);
		return v;
	}

	inline float get_float() {
		union M {
			uint32_t i;
			float f;
		} m;
		m.i = get_32();
		return m.f;
	}

	// Reads up to the size of `p_dst` and returns how many bytes were read. A short read sets the error flag.
	inline size_t get_buffer(Span<uint8_t> p_dst) {
		const size_t len = get_remaining_size() < p_dst.size() ? get_remaining_size() : p_dst.size();
		if (len < p_dst.size()) {
			error = true;
		}
		if (len > 0) {
			memcpy(p_dst.data(), data.data() + pos, len);
		}
		pos += len;
		return len;
	}

	// Moves the read position forward. Moving past the end sets the error flag.
	inline void skip(size_t count) {
		if (check_read(count)) {
			pos += count;
		}
	}

	// For API compatibility
	inline size_t get_position() const {
		return pos;
	}
};

} // namespace zylann

#endif // VOXEL_UTIL_SERIALIZATION_H
