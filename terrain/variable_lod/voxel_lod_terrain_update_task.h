#ifndef VOXEL_LOD_TERRAIN_UPDATE_TASK_H
#define VOXEL_LOD_TERRAIN_UPDATE_TASK_H

#include "../../engine/ids.h"
#include "../../engine/priority_dependency.h"
#include "../../storage/voxel_data.h"
#include "../../util/containers/std_vector.h"
#include "../../util/tasks/threaded_task.h"
#include "voxel_lod_terrain_update_data.h"

namespace zylann::voxel {

struct StreamingDependency;
struct MeshingDependency;
class BufferedTaskScheduler;

// Runs a part of the update loop of a VoxelLodTerrain.
// This part can run on another thread, so multiple terrains can update in parallel.
// There must be only one running at once per terrain.
// Note, this task does not include meshing and voxel generation. These are done with different tasks.
//
// IMPORTANT: The work done by this task must not involve any call to Godot's servers, directly or indirectly.
// These are deferred to the main thread.
//
class VoxelLodTerrainUpdateTask : public IThreadedTask {
public:
	VoxelLodTerrainUpdateTask(
			std::shared_ptr<VoxelData> p_data,
			std::shared_ptr<VoxelLodTerrainUpdateData> p_update_data,
			std::shared_ptr<StreamingDependency> p_streaming_dependency,
			std::shared_ptr<MeshingDependency> p_meshing_dependency,
			std::shared_ptr<PriorityDependency::ViewersData> p_shared_viewers_data,
			const VolumeID p_volume_id,
			const Transform3D p_volume_transform
	) :
			_data(p_data),
			_update_data(p_update_data),
			_streaming_dependency(p_streaming_dependency),
			_meshing_dependency(p_meshing_dependency),
			_shared_viewers_data(p_shared_viewers_data),
			_volume_id(p_volume_id),
			_volume_transform(p_volume_transform) {}

	~VoxelLodTerrainUpdateTask() {
		// If the task gets destroyed without running (dropped from the thread pool), still signal completion,
		// otherwise `wait_for_end_of_task()` would never return.
		if (!_has_run && _update_data != nullptr) {
			_update_data->notify_task_complete();
		}
	}

	const char *get_debug_name() const override {
		return "VoxelLodTerrainUpdate";
	}

	void run(ThreadedTaskContext &ctx) override;

	// Functions also used outside of this task

	static void flush_pending_lod_edits(
			VoxelLodTerrainUpdateData::State &state,
			VoxelData &data,
			const int mesh_block_size
	);

	static uint8_t get_transition_mask(
			const VoxelLodTerrainUpdateData::State &state,
			const Vector3i block_pos,
			unsigned int lod_index,
			unsigned int lod_count
	);

	// To use on loaded blocks
	static inline void schedule_mesh_update(
			VoxelLodTerrainUpdateData::MeshBlockState &block,
			const Vector3i bpos,
			StdVector<VoxelLodTerrainUpdateData::MeshToUpdate> &blocks_pending_update,
			const bool require_visual
	) {
		if (block.state != VoxelLodTerrainUpdateData::MESH_UPDATE_NOT_SENT) {
			if (block.visual_active || block.collision_active) {
				// Schedule an update
				block.state = VoxelLodTerrainUpdateData::MESH_UPDATE_NOT_SENT;
				block.update_list_index = blocks_pending_update.size();
				blocks_pending_update.push_back(
						VoxelLodTerrainUpdateData::MeshToUpdate{ bpos, TaskCancellationToken(), require_visual }
				);
			} else {
				// Just mark it as needing update, so the visibility system will schedule its update when needed.
				block.state = VoxelLodTerrainUpdateData::MESH_NEED_UPDATE;
			}
		}
	}

	static void send_block_save_requests(
			const VolumeID volume_id,
			const Span<VoxelData::BlockToSave> blocks_to_save,
			const std::shared_ptr<StreamingDependency> &stream_dependency,
			BufferedTaskScheduler &task_scheduler,
			const std::shared_ptr<AsyncDependencyTracker> tracker,
			const bool with_flush
	);

private:
	std::shared_ptr<VoxelData> _data;
	std::shared_ptr<VoxelLodTerrainUpdateData> _update_data;
	std::shared_ptr<StreamingDependency> _streaming_dependency;
	std::shared_ptr<MeshingDependency> _meshing_dependency;
	std::shared_ptr<PriorityDependency::ViewersData> _shared_viewers_data;
	VolumeID _volume_id;
	Transform3D _volume_transform;
	bool _has_run = false;
};

void update_transition_masks(
		VoxelLodTerrainUpdateData::State &state,
		const uint32_t lods_to_update_transitions,
		const unsigned int lod_count,
		const bool use_refcounts
);

void add_unloaded_saving_blocks(VoxelLodTerrainUpdateData::Lod &lod, Span<const VoxelData::BlockToSave> src);

} // namespace zylann::voxel

#endif // VOXEL_LOD_TERRAIN_UPDATE_TASK_H
