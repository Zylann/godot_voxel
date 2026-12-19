#ifndef VOXEL_REFINEMENT_MASK_H
#define VOXEL_REFINEMENT_MASK_H

#include "../../constants/voxel_constants.h"
#include "../../util/containers/fixed_array.h"
#include "../../util/containers/span.h"
#include "../../util/containers/std_unordered_set.h"
#include "../../util/math/vector3i.h"

namespace zylann::voxel {

// Sparse set of LOD octree nodes that may split because voxels under them were edited. VoxelLodTerrain uses it to
// refine edited areas below `refinement_lod` while unedited areas stay coarser.
//
// The set is graded, like a restricted octree: if a node of LOD L-1 may split, every LOD L node touching it may split
// too. Transvoxel only stitches neighbors that are one LOD apart, so this keeps refined areas free of cracks. It costs
// a halo of one block per LOD around edited areas.
class RefinementMask {
public:
	// `edited_lod0_blocks` are mesh block positions of LOD 0 that contain edited voxels. Duplicates are allowed.
	void build(Span<const Vector3i> edited_lod0_blocks, unsigned int lod_count);
	void clear();

	// Tells if the node at `block_pos` (mesh block coordinates at `lod_index`) may split into LOD `lod_index - 1`.
	bool contains(Vector3i block_pos, unsigned int lod_index) const {
		if (lod_index == 0 || lod_index >= _lod_count) {
			return false;
		}
		const StdUnorderedSet<Vector3i> &level = _levels[lod_index];
		return level.find(block_pos) != level.end();
	}

	unsigned int get_node_count(unsigned int lod_index) const {
		return lod_index < _lod_count ? _levels[lod_index].size() : 0;
	}

	unsigned int get_lod_count() const {
		return _lod_count;
	}

	bool is_empty() const {
		return _lod_count < 2 || _levels[1].empty();
	}

private:
	// Indexed by the LOD of the node that splits. Index 0 is unused.
	FixedArray<StdUnorderedSet<Vector3i>, constants::MAX_LOD> _levels;
	unsigned int _lod_count = 0;
};

// Distance under which `VoxelLodTerrain` splits octree nodes so that a voxel never covers more than `pixel_error`
// pixels on screen. Voxels at LOD L are 2^L wide and split under `lod_distance * 2^L`, so a voxel at the split
// distance covers `pixels_per_radian / lod_distance` pixels, whatever the LOD and the voxel scale.
float get_lod_distance_for_pixel_error(float vertical_fov_degrees, float viewport_height_pixels, float pixel_error);

} // namespace zylann::voxel

#endif // VOXEL_REFINEMENT_MASK_H
