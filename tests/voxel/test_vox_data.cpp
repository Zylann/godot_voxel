#include "test_vox_data.h"
#include "../../streams/vox/vox_data.h"
#include "../../util/containers/std_vector.h"
#include "../../util/godot/classes/file_access.h"
#include "../../util/testing/test_directory.h"
#include "../../util/testing/test_macros.h"

namespace zylann::voxel::tests {

namespace {

struct VoxWriter {
	StdVector<uint8_t> bytes;

	void put_u32(uint32_t v) {
		bytes.push_back(v & 0xff);
		bytes.push_back((v >> 8) & 0xff);
		bytes.push_back((v >> 16) & 0xff);
		bytes.push_back((v >> 24) & 0xff);
	}

	void put_id(const char *id) {
		for (int i = 0; i < 4; ++i) {
			bytes.push_back(id[i]);
		}
	}

	void begin_file() {
		put_id("VOX ");
		put_u32(150);
	}

	void put_chunk_header(const char *id, uint32_t content_size) {
		put_id(id);
		put_u32(content_size);
		put_u32(0); // Children size
	}

	void put_size_chunk(uint32_t x, uint32_t y, uint32_t z) {
		put_chunk_header("SIZE", 12);
		put_u32(x);
		put_u32(y);
		put_u32(z);
	}

	bool save(const String &path) const {
		Error err;
		Ref<FileAccess> f = zylann::godot::open_file(path, FileAccess::WRITE, err);
		if (f.is_null()) {
			return false;
		}
		for (const uint8_t b : bytes) {
			f->store_8(b);
		}
		return true;
	}
};

Error load_vox(const VoxWriter &w, const String &path) {
	ZN_TEST_ASSERT(w.save(path));
	magica::Data data;
	return data.load_from_file(path);
}

} // namespace

void test_vox_data_rejects_invalid_sizes() {
	zylann::testing::TestDirectory test_dir;
	ZN_TEST_ASSERT(test_dir.is_valid());
	const String path = test_dir.get_path().path_join("test.vox");

	// Valid model as a baseline
	{
		VoxWriter w;
		w.begin_file();
		w.put_size_chunk(2, 2, 2);
		w.put_chunk_header("XYZI", 4 + 4);
		w.put_u32(1);
		w.bytes.push_back(1);
		w.bytes.push_back(0);
		w.bytes.push_back(1);
		w.bytes.push_back(5);
		ZN_TEST_ASSERT(w.save(path));
		magica::Data data;
		ZN_TEST_ASSERT(data.load_from_file(path) == OK);
		ZN_TEST_ASSERT(data.get_model_count() == 1);
	}
	// Size large enough to be negative as a signed int
	{
		VoxWriter w;
		w.begin_file();
		w.put_size_chunk(0x80000000, 2, 2);
		w.put_chunk_header("XYZI", 4);
		w.put_u32(0);
		ZN_TEST_ASSERT(load_vox(w, path) != OK);
	}
	// Zero size
	{
		VoxWriter w;
		w.begin_file();
		w.put_size_chunk(2, 0, 2);
		ZN_TEST_ASSERT(load_vox(w, path) != OK);
	}
	// More voxels than the model can hold
	{
		VoxWriter w;
		w.begin_file();
		w.put_size_chunk(2, 2, 2);
		w.put_chunk_header("XYZI", 4);
		w.put_u32(9);
		ZN_TEST_ASSERT(load_vox(w, path) != OK);
	}
	// Truncated voxel list. This used to loop on end of file.
	{
		VoxWriter w;
		w.begin_file();
		w.put_size_chunk(2, 2, 2);
		w.put_chunk_header("XYZI", 4 + 4 * 8);
		w.put_u32(8);
		// Only one voxel actually present
		w.bytes.push_back(0);
		w.bytes.push_back(0);
		w.bytes.push_back(0);
		w.bytes.push_back(1);
		ZN_TEST_ASSERT(load_vox(w, path) != OK);
	}
}

} // namespace zylann::voxel::tests
