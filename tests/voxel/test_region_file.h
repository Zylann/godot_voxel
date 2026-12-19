#ifndef VOXEL_TEST_REGION_FILE_H
#define VOXEL_TEST_REGION_FILE_H

namespace zylann::voxel::tests {

void test_region_file();
void test_region_file_corrupt();
void test_region_file_free_sectors();
void test_region_file_v3_compatibility();
void test_region_file_overlapping_blocks();
void test_voxel_stream_region_files();
void test_voxel_stream_region_files_lods();

} // namespace zylann::voxel::tests

#endif // VOXEL_TEST_REGION_FILE_H
