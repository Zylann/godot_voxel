#include "region_file.h"
#include "../../streams/voxel_block_serializer.h"
#include "../../util/errors.h"
#include "../../util/godot/core/array.h"
#include "../../util/godot/core/string.h"
#include "../../util/io/log.h"
#include "../../util/math/funcs.h"
#include "../../util/profiling.h"
#include "../../util/string/format.h"
#include "file_utils.h"
#include <algorithm>

namespace zylann::voxel {

namespace {
// Version 4 has the same layout as version 3. The difference is that sectors may be free: blocks are no longer packed
// one after the other, so there can be unused sectors between them. Older versions of the module assume packed
// sectors when writing, so they must not write into version 4 files, which they refuse because of the version number.
const uint8_t FORMAT_VERSION = 4;

// Version 3 is like 4, except sectors are always packed (no free sectors between blocks). Such files are valid version
// 4 files, so they are read as-is, and only their version number is changed on the first write.
const uint8_t FORMAT_VERSION_LEGACY_3 = 3;

// Version 2 is like 3, but does not include any format information
const uint8_t FORMAT_VERSION_LEGACY_2 = 2;
// const uint8_t FORMAT_VERSION_LEGACY_1 = 1;

const char *FORMAT_REGION_MAGIC = "VXR_";
const uint32_t MAGIC_AND_VERSION_SIZE = 4 + 1;
const uint32_t FIXED_HEADER_DATA_SIZE = 7 + RegionFormat::CHANNEL_COUNT;
const uint32_t PALETTE_SIZE_IN_BYTES = 256 * 4;
} // namespace

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

const char *RegionFormat::FILE_EXTENSION = "vxr";

bool RegionFormat::validate() const {
	ERR_FAIL_COND_V(region_size.x < 0 || region_size.x >= static_cast<int>(MAX_BLOCKS_ACROSS), false);
	ERR_FAIL_COND_V(region_size.y < 0 || region_size.y >= static_cast<int>(MAX_BLOCKS_ACROSS), false);
	ERR_FAIL_COND_V(region_size.z < 0 || region_size.z >= static_cast<int>(MAX_BLOCKS_ACROSS), false);
	ERR_FAIL_COND_V(block_size_po2 <= 0, false);

	// Test worst case limits (this does not include arbitrary metadata, so it can't be 100% accurrate...)
	size_t bytes_per_block = 0;
	for (unsigned int i = 0; i < channel_depths.size(); ++i) {
		bytes_per_block += VoxelBuffer::get_depth_bit_count(channel_depths[i]) / 8;
	}
	bytes_per_block *= Vector3iUtil::get_volume_u64(Vector3iUtil::create(1 << block_size_po2));
	const size_t sectors_per_block = (bytes_per_block - 1) / sector_size + 1;
	ERR_FAIL_COND_V(sectors_per_block > RegionBlockInfo::MAX_SECTOR_COUNT, false);
	const size_t max_potential_sectors = Vector3iUtil::get_volume_u64(region_size) * sectors_per_block;
	ERR_FAIL_COND_V(max_potential_sectors > RegionBlockInfo::MAX_SECTOR_INDEX, false);

	return true;
}

bool RegionFormat::verify_block(const VoxelBuffer &block) const {
	ERR_FAIL_COND_V(block.get_size() != Vector3iUtil::create(1 << block_size_po2), false);
	for (unsigned int i = 0; i < VoxelBuffer::MAX_CHANNELS; ++i) {
		ERR_FAIL_COND_V(block.get_channel_depth(i) != channel_depths[i], false);
	}
	return true;
}

namespace {

uint32_t get_header_size_v3(const RegionFormat &format) {
	// Which file offset blocks data is starting
	// magic + version + blockinfos
	return MAGIC_AND_VERSION_SIZE + FIXED_HEADER_DATA_SIZE + (format.has_palette ? PALETTE_SIZE_IN_BYTES : 0) +
			Vector3iUtil::get_volume_u64(format.region_size) * sizeof(RegionBlockInfo);
}

bool save_header(
		FileAccess &f,
		uint8_t version,
		const RegionFormat &format,
		const StdVector<RegionBlockInfo> &block_infos
) {
	// `f` could be anywhere in the file, we seek to ensure we start at the beginning
	f.seek(0);

	zylann::godot::store_buffer(f, Span<const uint8_t>(reinterpret_cast<const uint8_t *>(FORMAT_REGION_MAGIC), 4));
	f.store_8(version);

	f.store_8(format.block_size_po2);

	f.store_8(format.region_size.x);
	f.store_8(format.region_size.y);
	f.store_8(format.region_size.z);

	for (unsigned int i = 0; i < format.channel_depths.size(); ++i) {
		f.store_8(format.channel_depths[i]);
	}

	f.store_16(format.sector_size);

	if (format.has_palette) {
		f.store_8(0xff);
		for (unsigned int i = 0; i < format.palette.size(); ++i) {
			const Color8 c = format.palette[i];
			f.store_8(c.r);
			f.store_8(c.g);
			f.store_8(c.b);
			f.store_8(c.a);
		}
	} else {
		f.store_8(0x00);
	}

	// TODO Deal with endianness, this should be little-endian
	zylann::godot::store_buffer(
			f,
			Span<const uint8_t>(
					reinterpret_cast<const uint8_t *>(block_infos.data()), block_infos.size() * sizeof(RegionBlockInfo)
			)
	);

#ifdef DEBUG_ENABLED
	const size_t blocks_begin_offset = f.get_position();
	CRASH_COND(blocks_begin_offset != get_header_size_v3(format));
#endif

	return true;
}

bool load_header(
		FileAccess &f,
		uint8_t &out_version,
		RegionFormat &out_format,
		StdVector<RegionBlockInfo> &out_block_infos
) {
	ERR_FAIL_COND_V(f.get_position() != 0, false);
	ERR_FAIL_COND_V(f.get_length() < MAGIC_AND_VERSION_SIZE, false);

	FixedArray<char, 5> magic;
	fill(magic, '\0');
	ERR_FAIL_COND_V(
			zylann::godot::get_buffer(f, Span<uint8_t>(reinterpret_cast<uint8_t *>(magic.data()), 4)) != 4, false
	);
	ERR_FAIL_COND_V(strcmp(magic.data(), FORMAT_REGION_MAGIC) != 0, false);

	const uint8_t version = f.get_8();
	if (version != FORMAT_VERSION && version != FORMAT_VERSION_LEGACY_3 && version != FORMAT_VERSION_LEGACY_2) {
		ZN_PRINT_ERROR(format("Unsupported region file version {}", int(version)));
		return false;
	}

	if (version == FORMAT_VERSION || version == FORMAT_VERSION_LEGACY_3) {
		out_format.block_size_po2 = f.get_8();

		out_format.region_size.x = f.get_8();
		out_format.region_size.y = f.get_8();
		out_format.region_size.z = f.get_8();

		for (unsigned int i = 0; i < out_format.channel_depths.size(); ++i) {
			const uint8_t d = f.get_8();
			ERR_FAIL_COND_V(d >= VoxelBuffer::DEPTH_COUNT, false);
			out_format.channel_depths[i] = static_cast<VoxelBuffer::Depth>(d);
		}

		out_format.sector_size = f.get_16();

		const uint8_t palette_size = f.get_8();
		if (palette_size == 0xff) {
			out_format.has_palette = true;
			for (unsigned int i = 0; i < out_format.palette.size(); ++i) {
				Color8 c;
				c.r = f.get_8();
				c.g = f.get_8();
				c.b = f.get_8();
				c.a = f.get_8();
				out_format.palette[i] = c;
			}

		} else if (palette_size == 0x00) {
			out_format.has_palette = false;

		} else {
			ZN_PRINT_ERROR(format("Unexpected palette value: {}", int(palette_size)));
			return false;
		}
	}

	out_version = version;
	out_block_infos.resize(Vector3iUtil::get_volume_u64(out_format.region_size));

	// TODO Deal with endianness
	const size_t blocks_len = out_block_infos.size() * sizeof(RegionBlockInfo);
	const size_t read_size = zylann::godot::get_buffer(f, Span<uint8_t>((uint8_t *)out_block_infos.data(), blocks_len));
	ERR_FAIL_COND_V(read_size != blocks_len, false);

	return true;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

RegionFile::RegionFile() {
	// Defaults
	_header.format.block_size_po2 = 4;
	_header.format.region_size = Vector3i(16, 16, 16);
	fill(_header.format.channel_depths, VoxelBuffer::DEPTH_8_BIT);
	_header.format.sector_size = 512;
}

RegionFile::~RegionFile() {
	close();
}

Error RegionFile::open(const String &fpath, bool create_if_not_found) {
	close();

	_file_path = fpath;

	Error file_error;
	// Open existing file for read and write permissions. This should not create the file if it doesn't exist.
	// Note, there is no read-only mode supported, because there was no need for it yet.
	Ref<FileAccess> f = zylann::godot::open_file(fpath, FileAccess::READ_WRITE, file_error);
	if (file_error != OK) {
		if (create_if_not_found) {
			CRASH_COND(f.is_valid());

			// Checking folders, needed for region "forests"
			const String fpath_base_dir = fpath.get_base_dir();
			const Error dir_err = check_directory_created_with_file_locker(fpath_base_dir);

			if (dir_err != OK) {
				return ERR_CANT_CREATE;
			}

			// This time, we attempt to create the file
			f = zylann::godot::open_file(fpath, FileAccess::WRITE_READ, file_error);
			if (file_error != OK) {
				ERR_PRINT(String("Failed to create file {0}").format(varray(fpath)));
				return file_error;
			}

			_header.version = FORMAT_VERSION;
			ERR_FAIL_COND_V(save_header(**f) == false, ERR_FILE_CANT_WRITE);

		} else {
			return file_error;
		}
	} else {
		CRASH_COND(f.is_null());
		const Error header_error = load_header(**f);
		if (header_error != OK) {
			return header_error;
		}
	}

	_file_access = f;

	build_sector_map();

#ifdef DEBUG_ENABLED
	debug_check();
#endif

	return OK;
}

Error RegionFile::close() {
	ZN_PROFILE_SCOPE();
	Error err = OK;
	if (_file_access.is_valid()) {
		if (_header_modified) {
			if (!save_header(**_file_access)) {
				// TODO Need to do a big pass on these errors codes so we can return meaningful ones...
				// Godot codes are quite limited
				err = ERR_FILE_CANT_WRITE;
			}
		}
		_file_access.unref();
	}
	_used_sectors.clear();
	_sector_map_valid = false;
	return err;
}

bool RegionFile::is_open() const {
	return _file_access.is_valid();
}

void RegionFile::flush() {
	if (!_file_access.is_valid()) {
		return;
	}
	if (_header_modified) {
		ZN_ASSERT_RETURN(save_header(**_file_access));
	}
	_file_access->flush();
}

bool RegionFile::set_format(const RegionFormat &format) {
	ERR_FAIL_COND_V_MSG(_file_access.is_valid(), false, "Can't set format when the file already exists");
	ERR_FAIL_COND_V(!format.validate(), false);

	// This will be the format used to create the next file if not found on open()
	_header.format = format;
	_header.blocks.resize(Vector3iUtil::get_volume_u64(format.region_size));

	return true;
}

const RegionFormat &RegionFile::get_format() const {
	return _header.format;
}

bool RegionFile::is_valid_block_position(const Vector3 position) const {
	return position.x >= 0 && //
			position.y >= 0 && //
			position.z >= 0 && //
			position.x < _header.format.region_size.x && //
			position.y < _header.format.region_size.y && //
			position.z < _header.format.region_size.z;
}

Error RegionFile::load_block(const Vector3i position, VoxelBuffer &out_block) {
	ERR_FAIL_COND_V(_file_access.is_null(), ERR_FILE_CANT_READ);
	FileAccess &f = **_file_access;

	ERR_FAIL_COND_V(!is_valid_block_position(position), ERR_INVALID_PARAMETER);
	const unsigned int lut_index = get_block_index_in_header(position);
	ERR_FAIL_COND_V(lut_index >= _header.blocks.size(), ERR_INVALID_PARAMETER);
	const RegionBlockInfo &block_info = _header.blocks[lut_index];

	if (block_info.data == 0) {
		return ERR_DOES_NOT_EXIST;
	}

	// Configure block format
	for (unsigned int channel_index = 0; channel_index < _header.format.channel_depths.size(); ++channel_index) {
		out_block.set_channel_depth(channel_index, _header.format.channel_depths[channel_index]);
	}

	const unsigned int sector_index = block_info.get_sector_index();
	const unsigned int block_begin = _blocks_begin_offset + sector_index * _header.format.sector_size;

	f.seek(block_begin);

	const unsigned int block_data_size = f.get_32();
	ERR_FAIL_COND_V_MSG(
			f.eof_reached(),
			ERR_FILE_CORRUPT,
			String("Region file truncated while reading block {0} in {1}").format(varray(position, _file_path))
	);
	// The block can't be larger than the sectors the header gives it
	ERR_FAIL_COND_V_MSG(
			sizeof(uint32_t) + block_data_size > block_info.get_sector_count() * _header.format.sector_size,
			ERR_FILE_CORRUPT,
			String("Block {0} in {1} has a size larger than its sectors").format(varray(position, _file_path))
	);

	ERR_FAIL_COND_V_MSG(
			!BlockSerializer::decompress_and_deserialize(f, block_data_size, out_block),
			ERR_PARSE_ERROR,
			String("Failed to read block {0}").format(varray(position))
	);

	// Blocks of a region file all have the size given by its format
	ERR_FAIL_COND_V_MSG(
			out_block.get_size() != Vector3iUtil::create(1 << _header.format.block_size_po2),
			ERR_FILE_CORRUPT,
			String("Block {0} in {1} has an unexpected size {2}")
					.format(varray(position, _file_path, out_block.get_size()))
	);

	return OK;
}

Error RegionFile::save_block(
		const Vector3i position,
		const VoxelBuffer &block,
		const CompressedData::Compression compression_mode
) {
	ERR_FAIL_COND_V(_header.format.verify_block(block) == false, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!is_valid_block_position(position), ERR_INVALID_PARAMETER);

	ERR_FAIL_COND_V(_file_access.is_null(), ERR_FILE_CANT_WRITE);
	FileAccess &f = **_file_access;

	// We should be allowed to migrate before write operations. This also makes sure the file is marked with the
	// version allowing free sectors before any is created.
	if (_header.version != FORMAT_VERSION) {
		ERR_FAIL_COND_V(migrate_to_latest(f) == false, ERR_UNAVAILABLE);
	}

	ERR_FAIL_COND_V_MSG(
			!_sector_map_valid,
			ERR_FILE_CORRUPT,
			String("Region file {0} has overlapping blocks, it can't be written to").format(varray(_file_path))
	);

	const unsigned int lut_index = get_block_index_in_header(position);
	ERR_FAIL_COND_V(lut_index >= _header.blocks.size(), ERR_INVALID_PARAMETER);
	RegionBlockInfo &block_info = _header.blocks[lut_index];

	BlockSerializer::SerializeResult res = BlockSerializer::serialize_and_compress(block, compression_mode);
	ERR_FAIL_COND_V(!res.success, ERR_INVALID_PARAMETER);
	const StdVector<uint8_t> &data = res.data;
	const size_t written_size = sizeof(uint32_t) + data.size();

	const uint32_t new_sector_count = get_sector_count_from_bytes(written_size);
	ERR_FAIL_COND_V(new_sector_count < 1, ERR_BUG);
	ERR_FAIL_COND_V_MSG(
			new_sector_count > RegionBlockInfo::MAX_SECTOR_COUNT,
			ERR_OUT_OF_MEMORY,
			String("Block {0} is too large to be saved in a region file with sector size {1}")
					.format(varray(position, _header.format.sector_size))
	);

	// The block is always written to sectors it doesn't currently occupy, and the header is updated only after that.
	// So if the process stops at any point, the header refers either to the old data or to the new data, both intact.
	// No other block is ever moved.
	const RegionBlockInfo old_block_info = block_info;

	const uint32_t new_sector_index = allocate_sectors(new_sector_count);
	if (new_sector_index + new_sector_count - 1 > RegionBlockInfo::MAX_SECTOR_INDEX) {
		free_sectors(new_sector_index, new_sector_count);
		ZN_PRINT_ERROR(format("Region file {} is full", _file_path));
		return ERR_OUT_OF_MEMORY;
	}

	const uint64_t block_offset = get_sector_offset(new_sector_index);
	f.seek(block_offset);
	f.store_32(data.size());
	zylann::godot::store_buffer(f, to_span(data));

	const uint64_t end_pos = f.get_position();
	if (written_size != (end_pos - block_offset)) {
		free_sectors(new_sector_index, new_sector_count);
		ZN_PRINT_ERROR(
				format("Failed to write block {} in {}: written_size: {}, block_offset: {}, end_pos: {}",
					   position,
					   _file_path,
					   written_size,
					   block_offset,
					   end_pos)
		);
		return ERR_FILE_CANT_WRITE;
	}

	if (new_sector_index + new_sector_count == _used_sectors.size()) {
		// Written at the end of the file: make the file end at a sector boundary
		pad_to_sector_size(f);
	}

	block_info.data = 0;
	block_info.set_sector_index(new_sector_index);
	block_info.set_sector_count(new_sector_count);
	const Error header_err = save_block_info(f, lut_index);
	if (header_err != OK) {
		// The header may still refer to the old sectors, so keep them
		block_info = old_block_info;
		free_sectors(new_sector_index, new_sector_count);
		return header_err;
	}

	if (old_block_info.data != 0) {
		free_sectors(old_block_info.get_sector_index(), old_block_info.get_sector_count());
	}

	return OK;
}

void RegionFile::pad_to_sector_size(FileAccess &f) {
	const int64_t rpos = f.get_position() - _blocks_begin_offset;
	if (rpos == 0) {
		return;
	}
	ZN_ASSERT_RETURN(rpos > 0);
	const int64_t pad = int64_t(_header.format.sector_size) - (rpos - 1) % int64_t(_header.format.sector_size) - 1;
	ZN_ASSERT_RETURN(pad >= 0);
	if (pad == 0) {
		return;
	}
	// One write instead of one virtual call per byte
	StdVector<uint8_t> zeros;
	zeros.resize(pad, 0);
	zylann::godot::store_buffer(f, to_span(zeros));
}

uint64_t RegionFile::get_sector_offset(uint32_t sector_index) const {
	return uint64_t(_blocks_begin_offset) + uint64_t(sector_index) * _header.format.sector_size;
}

void RegionFile::build_sector_map() {
	// Sectors used by blocks are found from the header. Every other sector before the last used one is free.
	_used_sectors.clear();
	_sector_map_valid = true;

	for (unsigned int i = 0; i < _header.blocks.size(); ++i) {
		const RegionBlockInfo b = _header.blocks[i];
		if (b.data == 0) {
			continue;
		}
		const uint32_t begin = b.get_sector_index();
		const uint32_t end = begin + b.get_sector_count();
		if (end > _used_sectors.size()) {
			_used_sectors.resize(end, 0);
		}
		for (uint32_t si = begin; si < end; ++si) {
			if (_used_sectors[si] != 0) {
				// Two blocks claim the same sector. Writing could then overwrite another block, so it is refused.
				// Reading is still allowed.
				if (_sector_map_valid) {
					ZN_PRINT_ERROR(format(
							"Region file {} is corrupt: block {} overlaps another block at sector {}. Writing to this "
							"file is disabled.",
							_file_path,
							get_block_position_from_index(i),
							si
					));
				}
				_sector_map_valid = false;
			}
			_used_sectors[si] = 1;
		}
	}
}

uint32_t RegionFile::allocate_sectors(uint32_t count) {
	ZN_ASSERT(count > 0);

	// First fit in free sectors between blocks
	uint32_t run_begin = 0;
	uint32_t run_length = 0;
	for (uint32_t si = 0; si < _used_sectors.size(); ++si) {
		if (_used_sectors[si] != 0) {
			run_length = 0;
			continue;
		}
		if (run_length == 0) {
			run_begin = si;
		}
		++run_length;
		if (run_length == count) {
			for (uint32_t i = run_begin; i < run_begin + count; ++i) {
				_used_sectors[i] = 1;
			}
			return run_begin;
		}
	}

	// Otherwise at the end. If the last sectors are free, extend them.
	const uint32_t begin = run_length > 0 ? run_begin : _used_sectors.size();
	_used_sectors.resize(begin + count, 0);
	for (uint32_t i = begin; i < begin + count; ++i) {
		_used_sectors[i] = 1;
	}
	return begin;
}

void RegionFile::free_sectors(uint32_t begin, uint32_t count) {
	ZN_ASSERT_RETURN(begin + count <= _used_sectors.size());
	for (uint32_t i = begin; i < begin + count; ++i) {
		_used_sectors[i] = 0;
	}
	// Free sectors at the end are not part of the file anymore, the next block written at the end will go there.
	// Note: the file is not truncated, because `FileAccess` can't do that.
	while (_used_sectors.size() > 0 && _used_sectors.back() == 0) {
		_used_sectors.pop_back();
	}
}

Error RegionFile::save_block_info(FileAccess &f, unsigned int lut_index) {
	// Writes only the entry of one block in the header, which sits right before the first sector
	const uint64_t table_offset =
			uint64_t(_blocks_begin_offset) - uint64_t(_header.blocks.size()) * sizeof(RegionBlockInfo);
	f.seek(table_offset + uint64_t(lut_index) * sizeof(RegionBlockInfo));
	// TODO Deal with endianness, this should be little-endian (same as the whole header)
	f.store_32(_header.blocks[lut_index].data);
	ERR_FAIL_COND_V(f.get_error() != OK && f.get_error() != ERR_FILE_EOF, ERR_FILE_CANT_WRITE);
	return OK;
}

bool RegionFile::save_header(FileAccess &f) {
	// We should be allowed to migrate before write operations.
	if (_header.version != FORMAT_VERSION) {
		ERR_FAIL_COND_V(migrate_to_latest(f) == false, false);
	}
	ERR_FAIL_COND_V(!zylann::voxel::save_header(f, _header.version, _header.format, _header.blocks), false);
	_blocks_begin_offset = f.get_position();
	_header_modified = false;
	return true;
}

bool RegionFile::migrate_from_v2_to_v3(FileAccess &f, RegionFormat &format) {
	ZN_PRINT_VERBOSE(zylann::format("Migrating region file {} from v2 to v3", _file_path));

	// We can migrate if we know in advance what format the file should contain.
	ERR_FAIL_COND_V_MSG(format.block_size_po2 == 0, false, "Cannot migrate without knowing the correct format");

	// Which file offset blocks data is starting
	// magic + version + blockinfos
	const unsigned int old_header_size = Vector3iUtil::get_volume_u64(format.region_size) * sizeof(uint32_t);

	const unsigned int new_header_size = get_header_size_v3(format) - MAGIC_AND_VERSION_SIZE;
	ERR_FAIL_COND_V_MSG(new_header_size < old_header_size, false, "New version is supposed to have larger header");

	const unsigned int extra_bytes_needed = new_header_size - old_header_size;

	f.seek(MAGIC_AND_VERSION_SIZE);
	zylann::godot::insert_bytes(f, extra_bytes_needed);

	// Set version because otherwise `save_header` will attempt to migrate again causing stack-overflow
	_header.version = FORMAT_VERSION;

	return save_header(f);
}

bool RegionFile::migrate_to_latest(FileAccess &f) {
	ERR_FAIL_COND_V(_file_path.is_empty(), false);

	uint8_t version = _header.version;

	// Make a backup?
	// {
	// 	DirAccessRef da = DirAccess::create_for_path(_file_path.get_base_dir());
	// 	ERR_FAIL_COND_V_MSG(!da, false, String("Can't make a backup before migrating {0}").format(varray(_file_path)));
	// 	da->copy(_file_path, _file_path + ".backup");
	// }

	if (version == FORMAT_VERSION_LEGACY_2) {
		// This writes the latest version directly, since v3 to v4 changes nothing in the layout
		ERR_FAIL_COND_V(!migrate_from_v2_to_v3(f, _header.format), false);
		version = FORMAT_VERSION;
	}

	if (version == FORMAT_VERSION_LEGACY_3) {
		// Same layout, only the version number changes. That has to be written before any sector becomes free.
		ZN_PRINT_VERBOSE(zylann::format("Migrating region file {} from v3 to v4", _file_path));
		_header.version = FORMAT_VERSION;
		ERR_FAIL_COND_V(!save_header(f), false);
		version = FORMAT_VERSION;
	}

	if (version != FORMAT_VERSION) {
		ERR_PRINT(String("Invalid file version: {0}").format(varray(version)));
		return false;
	}

	_header.version = version;
	return true;
}

Error RegionFile::load_header(FileAccess &f) {
	ERR_FAIL_COND_V(!zylann::voxel::load_header(f, _header.version, _header.format, _header.blocks), ERR_PARSE_ERROR);
	_blocks_begin_offset = f.get_position();
	return OK;
}

unsigned int RegionFile::get_block_index_in_header(const Vector3i &rpos) const {
	return Vector3iUtil::get_zxy_index(rpos, _header.format.region_size);
}

Vector3i RegionFile::get_block_position_from_index(uint32_t i) const {
	return Vector3iUtil::from_zxy_index(i, _header.format.region_size);
}

uint32_t RegionFile::get_sector_count_from_bytes(uint32_t size_in_bytes) const {
	return (size_in_bytes - 1) / _header.format.sector_size + 1;
}

unsigned int RegionFile::get_header_block_count() const {
	ERR_FAIL_COND_V(!is_open(), 0);
	return _header.blocks.size();
}

bool RegionFile::has_block(Vector3i position) const {
	ERR_FAIL_COND_V(!is_open(), false);
	ERR_FAIL_COND_V(!is_valid_block_position(position), false);
	const unsigned int bi = get_block_index_in_header(position);
	return _header.blocks[bi].data != 0;
}

bool RegionFile::has_block(unsigned int index) const {
	ERR_FAIL_COND_V(!is_open(), false);
	CRASH_COND(index >= _header.blocks.size());
	return _header.blocks[index].data != 0;
}

// Checks to detect some corruption signs in the file
void RegionFile::debug_check() {
	ERR_FAIL_COND(!is_open());
	ERR_FAIL_COND(_file_access.is_null());
	FileAccess &f = **_file_access;
	const size_t file_len = f.get_length();

	for (unsigned int lut_index = 0; lut_index < _header.blocks.size(); ++lut_index) {
		const RegionBlockInfo &block_info = _header.blocks[lut_index];
		const Vector3i position = get_block_position_from_index(lut_index);
		if (block_info.data == 0) {
			continue;
		}
		const unsigned int sector_index = block_info.get_sector_index();
		const unsigned int block_begin = _blocks_begin_offset + sector_index * _header.format.sector_size;
		if (block_begin >= file_len) {
			ZN_PRINT_ERROR(format(
					"LUT {} {}: offset {} is larger than file size {}", lut_index, position, block_begin, file_len
			));
			continue;
		}
		f.seek(block_begin);
		const size_t block_data_size = f.get_32();
		const size_t pos = f.get_position();
		const size_t remaining_size = file_len - pos;
		if (block_data_size > remaining_size) {
			ZN_PRINT_ERROR(
					format("LUT {} {}: block size {} at offset {} is larger than remaining size {}",
						   lut_index,
						   position,
						   block_data_size,
						   block_begin,
						   remaining_size)
			);
		}
	}
}

} // namespace zylann::voxel
