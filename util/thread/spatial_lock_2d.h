#ifndef ZN_SPATIAL_LOCK_2D_H
#define ZN_SPATIAL_LOCK_2D_H

#include "../math/box_bounds_2i.h"
#include "spatial_lock.h"

namespace zylann::voxel {

using SpatialLock2D = SpatialLock<BoxBounds2i>;

} // namespace zylann::voxel

#endif // ZN_SPATIAL_LOCK_2D_H
