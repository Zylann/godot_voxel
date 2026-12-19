#ifndef VOXEL_TESTS_VOXEL_INSTANCER_H
#define VOXEL_TESTS_VOXEL_INSTANCER_H

namespace zylann::voxel::tests {

void test_instance_data_serialization();
void test_instance_generator_material_filter_issue774();
void test_instance_generator_max_height_only_keeps_negative_heights();
void test_instance_generator_material_filter_without_custom_array();

} // namespace zylann::voxel::tests

#endif // VOXEL_TESTS_VOXEL_INSTANCER_H
