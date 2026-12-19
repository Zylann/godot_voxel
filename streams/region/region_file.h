#ifndef REGION_FILE_H
#define REGION_FILE_H

#include "../../storage/voxel_buffer.h"
#include "../../util/containers/fixed_array.h"
#include "../../util/containers/std_vector.h"
#include "../../util/godot/classes/file_access.h"
#include "../../util/math/color8.h"
#include "../../util/math/vector3i.h"
#include "../compressed_data.h"

namespace zylann::voxel {

struct RegionFormat {
	static const char *FILE_EXTENSION;
	static const uint32_t MAX_BLOCKS_ACROSS = 255;
	static const uint32_t CHANNEL_COUNT = 8;

	static_assert(CHANNEL_COUNT == VoxelBuffer::MAX_CHANNELS, "This format doesn't support variable channel count");

	// How many voxels in a cubic block, as power of two
	uint8_t block_size_po2 = 0;
	// How many blocks across all dimensions (stored as 3 bytes)
	Vector3i region_size;
	FixedArray<VoxelBuffer::Depth, CHANNEL_COUNT> channel_depths;
	// Blocks are stored at offsets multiple of that size
	uint32_t sector_size = 0;
	FixedArray<Color8, 256> palette;
	bool has_palette = false;

	bool validate() const;
	bool verify_block(const VoxelBuffer &block) const;
};

struct RegionBlockInfo {
	static const unsigned int MAX_SECTOR_INDEX = 0xffffff;
	static const unsigned int MAX_SECTOR_COUNT = 0xff;

	// AAAB
	// A: 3 bytes for sector index
	// B: 1 byte for size of the block, in sectors
	uint32_t data = 0;

	inline uint32_t get_sector_index() const {
		return data >> 8;
	}

	inline void set_sector_index(uint32_t i) {
		CRASH_COND(i > MAX_SECTOR_INDEX);
		data = (i << 8) | (data & 0xff);
	}

	inline uint32_t get_sector_count() const {
		return data & 0xff;
	}

	inline void set_sector_count(uint32_t c) {
		CRASH_COND(c > 0xff);
		data = (c & 0xff) | (data & 0xffffff00);
	}
};

static_assert(sizeof(RegionBlockInfo) == 4, "Data in this struct must have a consistent size on all target platforms.");

// Archive file storing voxels in a fixed sparse grid data structure.
// The format is designed to be easily writable in chunks so it can be used for partial in-game loading and saving.
// Inspired by https://www.seedofandromeda.com/blogs/1-creating-a-region-file-system-for-a-voxel-game
// (if that link doesn't work, it can be found on Wayback Machine)
//
// This is a stream implementation, where the file handle remains in use for read and write and only keeps a fraction
// of data in memory.
// It isn't thread-safe.
//
class RegionFile {
public:
	RegionFile();
	~RegionFile();

	Error open(const String &fpath, bool create_if_not_found);
	Error close();
	bool is_open() const;
	void flush();

	bool set_format(const RegionFormat &format);
	const RegionFormat &get_format() const;

	Error load_block(const Vector3i position, VoxelBuffer &out_block);
	Error save_block(
			const Vector3i position,
			const VoxelBuffer &block,
			const CompressedData::Compression compression_mode
	);

	unsigned int get_header_block_count() const;
	bool has_block(Vector3i position) const;
	bool has_block(unsigned int index) const;
	Vector3i get_block_position_from_index(uint32_t i) const;

	void debug_check();

	bool is_valid_block_position(const Vector3 position) const;

private:
	bool save_header(FileAccess &f);
	Error load_header(FileAccess &f);

	unsigned int get_block_index_in_header(const Vector3i &rpos) const;
	uint32_t get_sector_count_from_bytes(uint32_t size_in_bytes) const;

	void pad_to_sector_size(FileAccess &f);
	uint64_t get_sector_offset(uint32_t sector_index) const;

	void build_sector_map();
	// Marks `count` free consecutive sectors as used and returns the index of the first one. Free sectors between
	// blocks are reused first; otherwise sectors are added at the end of the file.
	uint32_t allocate_sectors(uint32_t count);
	void free_sectors(uint32_t begin, uint32_t count);
	Error save_block_info(FileAccess &f, unsigned int lut_index);

	bool migrate_to_latest(FileAccess &f);
	bool migrate_from_v2_to_v3(FileAccess &f, RegionFormat &format);

	struct Header {
		uint8_t version = -1;
		RegionFormat format;
		// Location and size of blocks, indexed by flat position.
		// This table always has the same size,
		// and the same index always corresponds to the same 3D position.
		StdVector<RegionBlockInfo> blocks;
	};

	Ref<FileAccess> _file_access;
	bool _header_modified = false;

	Header _header;

	// For each sector of the file, 1 if a block uses it, 0 if it is free. Built from the header when the file is
	// opened. Its size is the number of sectors the file uses, so free sectors at the end are not included.
	StdVector<uint8_t> _used_sectors;
	// False if two blocks of the header claim the same sector, in which case writing is refused.
	bool _sector_map_valid = false;
	uint32_t _blocks_begin_offset;
	String _file_path;
};

} // namespace zylann::voxel

#endif // REGION_FILE_H
