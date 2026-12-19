#include "voxel_stream_cache.h"

namespace zylann::voxel {

bool VoxelStreamCache::load_voxel_block(Vector3i position, uint8_t lod_index, VoxelBuffer &out_voxels) {
	const Lod &lod = _cache[lod_index];

	RWLockRead rlock(lod.rw_lock);

	auto it = lod.blocks.find(position);

	if (it == lod.blocks.end()) {
		// Not in cache, will have to query
		return false;

	} else {
		const Block &block = it->second;
		if (!block.has_voxels) {
			// Has a block in cache but there is no voxel data
			return false;
		}
		// In cache, serve it

		// Copying is required since the cache has ownership on its data,
		// and the requests wants us to populate the buffer it provides
		block.voxels.copy_to(out_voxels, true);

		return true;
	}
}

void VoxelStreamCache::save_voxel_block(Vector3i position, uint8_t lod_index, VoxelBuffer &voxels) {
	Lod &lod = _cache[lod_index];
	RWLockWrite wlock(lod.rw_lock);
	auto it = lod.blocks.find(position);

	ZN_ASSERT_RETURN_MSG(
			!Vector3iUtil::is_empty_size(voxels.get_size()), "Saving voxel buffer with empty size is not expected. Bug?"
	);

	if (it == lod.blocks.end()) {
		// Not cached yet, create an entry
		Block b;
		b.position = position;
		b.lod = lod_index;
		// TODO Optimization: if we know the buffer is not shared, we could use move instead
		voxels.copy_to(b.voxels, true);
		b.has_voxels = true;
		lod.blocks.insert(std::make_pair(position, std::move(b)));
		++_count;

	} else {
		// Cached already, overwrite
		voxels.move_to(it->second.voxels);
		it->second.has_voxels = true;
	}
}

#ifdef VOXEL_ENABLE_INSTANCER

bool VoxelStreamCache::load_instance_block(
		Vector3i position,
		uint8_t lod_index,
		UniquePtr<InstanceBlockData> &out_instances
) {
	const Lod &lod = _cache[lod_index];
	lod.rw_lock.read_lock();
	auto it = lod.blocks.find(position);

	if (it == lod.blocks.end()) {
		// Not in cache, will have to query
		lod.rw_lock.read_unlock();
		return false;

	} else if (!it->second.has_instances) {
		// Has a block in cache but there is no instance data, will have to query
		lod.rw_lock.read_unlock();
		return false;

	} else {
		// In cache, serve it

		if (it->second.instances == nullptr) {
			out_instances = nullptr;

		} else {
			// Copying is required since the cache has ownership on its data
			out_instances = make_unique_instance<InstanceBlockData>();
			it->second.instances->copy_to(*out_instances);
		}

		lod.rw_lock.read_unlock();
		return true;
	}
}

void VoxelStreamCache::save_instance_block(
		Vector3i position,
		uint8_t lod_index,
		UniquePtr<InstanceBlockData> instances
) {
	Lod &lod = _cache[lod_index];
	RWLockWrite wlock(lod.rw_lock);
	auto it = lod.blocks.find(position);

	if (it == lod.blocks.end()) {
		// Not cached yet, create an entry
		Block b;
		b.position = position;
		b.lod = lod_index;
		b.instances = std::move(instances);
		b.has_instances = true;
		lod.blocks.insert(std::make_pair(position, std::move(b)));
		++_count;

	} else {
		// Cached already, overwrite
		it->second.instances = std::move(instances);
		it->second.has_instances = true;
	}
}

#endif

void VoxelStreamCache::restore_block(Block &&block) {
	ZN_ASSERT_RETURN(block.lod >= 0 && block.lod < static_cast<int>(_cache.size()));
	Lod &lod = _cache[block.lod];
	RWLockWrite wlock(lod.rw_lock);
	auto it = lod.blocks.find(block.position);

	if (it == lod.blocks.end()) {
		const Vector3i position = block.position;
		lod.blocks.insert(std::make_pair(position, std::move(block)));
		++_count;
		return;
	}

	Block &newer = it->second;
	if (!newer.has_voxels && block.has_voxels) {
		newer.has_voxels = true;
		newer.voxels_deleted = block.voxels_deleted;
		block.voxels.move_to(newer.voxels);
	}
#ifdef VOXEL_ENABLE_INSTANCER
	if (!newer.has_instances && block.has_instances) {
		newer.has_instances = true;
		newer.instances = std::move(block.instances);
	}
#endif
}

unsigned int VoxelStreamCache::get_indicative_block_count() const {
	return _count;
}

} // namespace zylann::voxel
