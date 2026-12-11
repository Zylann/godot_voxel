#ifndef VOXEL_TEST_STORAGE_FUNCS_H
#define VOXEL_TEST_STORAGE_FUNCS_H

namespace zylann::voxel::tests {

void test_encode_weights_packed_u16();
void test_copy_3d_region_zxy();
void test_transform_3d_array_zxy();
void test_sdf_16bit_encoding_roundtrip();

} // namespace zylann::voxel::tests

#endif // VOXEL_TEST_STORAGE_FUNCS_H
