#ifndef ZN_SPATIAL_LOCK_3D_H
#define ZN_SPATIAL_LOCK_3D_H

#include "../math/box_bounds_3i.h"
#include "spatial_lock.h"

namespace zylann {

using SpatialLock3D = SpatialLock<BoxBounds3i>;

} // namespace zylann

#endif // ZN_SPATIAL_LOCK_3D_H
