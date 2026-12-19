#include "refinement_mask.h"
#include "../../util/errors.h"
#include "../../util/math/funcs.h"
#include <cmath>

namespace zylann::voxel {

namespace {

// Adds the parents of every node in `src` and of their 26 neighbors to `dst`.
void insert_dilated_parents(const StdUnorderedSet<Vector3i> &src, StdUnorderedSet<Vector3i> &dst) {
	for (const Vector3i pos : src) {
		Vector3i d;
		for (d.z = -1; d.z <= 1; ++d.z) {
			for (d.x = -1; d.x <= 1; ++d.x) {
				for (d.y = -1; d.y <= 1; ++d.y) {
					dst.insert((pos + d) >> 1);
				}
			}
		}
	}
}

} // namespace

void RefinementMask::clear() {
	for (unsigned int i = 0; i < _levels.size(); ++i) {
		_levels[i].clear();
	}
	_lod_count = 0;
}

void RefinementMask::build(Span<const Vector3i> edited_lod0_blocks, unsigned int lod_count) {
	clear();
	ZN_ASSERT_RETURN(lod_count <= constants::MAX_LOD);
	_lod_count = lod_count;
	if (lod_count < 2 || edited_lod0_blocks.size() == 0) {
		return;
	}

	// Edited LOD 0 blocks are dilated too: meshes read one voxel beyond their block, so an edit near a border also
	// changes the neighbor mesh. Dilating also keeps the LOD 0 area graded against LOD 1.
	StdUnorderedSet<Vector3i> edited;
	edited.reserve(edited_lod0_blocks.size());
	for (const Vector3i pos : edited_lod0_blocks) {
		edited.insert(pos);
	}
	insert_dilated_parents(edited, _levels[1]);

	// A node of LOD L-1 can only split if all the LOD L-1 nodes around it exist, which needs their LOD L parents to
	// split as well.
	for (unsigned int lod_index = 2; lod_index < lod_count; ++lod_index) {
		insert_dilated_parents(_levels[lod_index - 1], _levels[lod_index]);
	}
}

float get_lod_distance_for_pixel_error(float vertical_fov_degrees, float viewport_height_pixels, float pixel_error) {
	ZN_ASSERT_RETURN_V(vertical_fov_degrees > 0.f && vertical_fov_degrees < 180.f, 0.f);
	ZN_ASSERT_RETURN_V(viewport_height_pixels > 0.f, 0.f);
	ZN_ASSERT_RETURN_V(pixel_error > 0.f, 0.f);
	const float half_fov = math::deg_to_rad(vertical_fov_degrees) * 0.5f;
	const float pixels_per_radian = viewport_height_pixels / (2.f * std::tan(half_fov));
	return pixels_per_radian / pixel_error;
}

} // namespace zylann::voxel
