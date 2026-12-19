#include "test_refinement_mask.h"
#include "../../terrain/variable_lod/refinement_mask.h"
#include "../../util/containers/std_vector.h"
#include "../../util/testing/test_macros.h"
#include <cmath>

namespace zylann::voxel::tests {

namespace {

template <typename F>
void for_each_neighbor_and_self(Vector3i pos, F f) {
	Vector3i d;
	for (d.z = -1; d.z <= 1; ++d.z) {
		for (d.x = -1; d.x <= 1; ++d.x) {
			for (d.y = -1; d.y <= 1; ++d.y) {
				f(pos + d);
			}
		}
	}
}

} // namespace

void test_refinement_mask_grading() {
	const unsigned int lod_count = 6;
	StdVector<Vector3i> edited;
	edited.push_back(Vector3i(0, 0, 0));
	edited.push_back(Vector3i(-1, 0, 0));
	edited.push_back(Vector3i(5, -3, 7));
	edited.push_back(Vector3i(5, -3, 7)); // Duplicates are allowed

	RefinementMask mask;
	mask.build(to_span(edited), lod_count);
	ZN_TEST_ASSERT(mask.get_lod_count() == lod_count);
	ZN_TEST_ASSERT(!mask.is_empty());

	// LOD 0 is never split
	ZN_TEST_ASSERT(!mask.contains(Vector3i(), 0));
	// Nor beyond the LOD count
	ZN_TEST_ASSERT(!mask.contains(Vector3i(), lod_count));

	// Edited blocks and their neighbors are shown at LOD 0, so their LOD 1 parents split
	for (const Vector3i pos : edited) {
		for_each_neighbor_and_self(pos, [&mask](Vector3i npos) { //
			ZN_TEST_ASSERT(mask.contains(npos >> 1, 1));
		});
	}

	// Grading: when a node of LOD L-1 splits, all LOD L-1 nodes around it must exist, so their parents split
	for (unsigned int lod_index = 2; lod_index < lod_count; ++lod_index) {
		Vector3i pos;
		const int r = 16;
		for (pos.z = -r; pos.z <= r; ++pos.z) {
			for (pos.x = -r; pos.x <= r; ++pos.x) {
				for (pos.y = -r; pos.y <= r; ++pos.y) {
					if (!mask.contains(pos, lod_index - 1)) {
						continue;
					}
					for_each_neighbor_and_self(pos, [&mask, lod_index](Vector3i npos) {
						ZN_TEST_ASSERT(mask.contains(npos >> 1, lod_index));
					});
				}
			}
		}
	}

	// Areas away from edits don't refine
	ZN_TEST_ASSERT(!mask.contains(Vector3i(20, 0, 0) >> 1, 1));
	ZN_TEST_ASSERT(!mask.contains(Vector3i(-40, 0, 0) >> 3, 3));

	// The cost of an edit stays bounded at every LOD: a single edited block refines at most a 3x3x3 halo of nodes
	{
		const Vector3i single(3, 2, 1);
		RefinementMask single_mask;
		single_mask.build(Span<const Vector3i>(&single, 1), lod_count);
		for (unsigned int lod_index = 1; lod_index < lod_count; ++lod_index) {
			const unsigned int count = single_mask.get_node_count(lod_index);
			ZN_TEST_ASSERT(count >= 1 && count <= 27);
		}
	}
}

void test_refinement_mask_empty() {
	RefinementMask mask;
	ZN_TEST_ASSERT(mask.is_empty());
	ZN_TEST_ASSERT(!mask.contains(Vector3i(), 1));

	mask.build(Span<const Vector3i>(), 4);
	ZN_TEST_ASSERT(mask.is_empty());
	ZN_TEST_ASSERT(!mask.contains(Vector3i(), 1));

	// A single LOD can't be refined
	const Vector3i pos;
	mask.build(Span<const Vector3i>(&pos, 1), 1);
	ZN_TEST_ASSERT(mask.is_empty());

	mask.build(Span<const Vector3i>(&pos, 1), 3);
	ZN_TEST_ASSERT(!mask.is_empty());
	mask.clear();
	ZN_TEST_ASSERT(mask.is_empty());
	ZN_TEST_ASSERT(!mask.contains(Vector3i(), 1));
}

void test_lod_distance_for_pixel_error() {
	// 1080 pixels with a 75 degree vertical field of view is about 704 pixels per radian
	const float one_pixel = get_lod_distance_for_pixel_error(75.f, 1080.f, 1.f);
	ZN_TEST_ASSERT(std::abs(one_pixel - 703.8f) < 1.f);

	// Twice the error halves the distance
	const float two_pixels = get_lod_distance_for_pixel_error(75.f, 1080.f, 2.f);
	ZN_TEST_ASSERT(std::abs(two_pixels * 2.f - one_pixel) < 0.01f);

	// Default LOD distance of 48 is about 15 pixels
	const float pixel_error_at_48 = one_pixel / 48.f;
	ZN_TEST_ASSERT(pixel_error_at_48 > 14.f && pixel_error_at_48 < 15.f);

	// The default refinement distance is about 2 pixels
	ZN_TEST_ASSERT(std::abs(two_pixels - constants::DEFAULT_REFINEMENT_LOD_DISTANCE) < 1.f);
}

} // namespace zylann::voxel::tests
