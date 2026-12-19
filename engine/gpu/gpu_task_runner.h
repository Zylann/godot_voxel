#ifndef VOXEL_GPU_TASK_RUNNER_H
#define VOXEL_GPU_TASK_RUNNER_H

#include "../../util/containers/span.h"
#include "../../util/containers/std_vector.h"
#include "../../util/godot/core/packed_byte_array.h"
#include "../../util/godot/core/rid.h"
#include "../../util/godot/macros.h"
#include "../../util/macros.h"
#include "../../util/thread/mutex.h"
#include "../../util/thread/semaphore.h"
#include "../../util/thread/thread.h"

#include "compute_shader.h"
#include "gpu_storage_buffer_pool.h"

#include <atomic>

ZN_GODOT_FORWARD_DECLARE(class RenderingDevice)
#ifdef ZN_GODOT_EXTENSION
using namespace godot;
#endif

namespace zylann::voxel {

class GPUStorageBufferPool;

struct BaseGPUResources {
	ComputeShaderInternal dilate_normalmap_shader;
	ComputeShaderInternal detail_gather_hits_shader;
	ComputeShaderInternal detail_normalmap_shader;
	ComputeShaderInternal detail_modifier_sphere_shader;
	ComputeShaderInternal detail_modifier_mesh_shader;
	ComputeShaderInternal block_modifier_sphere_shader;
	ComputeShaderInternal block_modifier_mesh_shader;

	RID filtering_sampler_rid;

	void load(RenderingDevice &rd);
	void clear(RenderingDevice &rd);
};

struct GPUTaskContext {
	RenderingDevice &rendering_device;
	GPUStorageBufferPool &storage_buffer_pool;
	const BaseGPUResources &base_resources;

	// Buffer shared by multiple tasks in the current batch.
	// It will be downloaded in one go before collection, which is faster than downloading multiple individual buffers.
	unsigned int shared_output_buffer_begin = 0; // In bytes
	unsigned int shared_output_buffer_size = 0; // In bytes
	RID shared_output_buffer_rid;
	PackedByteArray downloaded_shared_output_data;

	GPUTaskContext(RenderingDevice &rd, GPUStorageBufferPool &sb_pool, const BaseGPUResources &br) :
			rendering_device(rd), storage_buffer_pool(sb_pool), base_resources(br) {}

	// Asynchronous downloads, to request during `prepare` after the work producing the data has been recorded.
	// They complete during the batch's single sync with the device, instead of each blocking download stalling the
	// device again (Godot 4.4+ API). Returns a slot to pass to `take_downloaded_data` during `collect`.
	unsigned int request_buffer_download(RID buffer_rid, unsigned int offset_bytes, unsigned int size_bytes);
	unsigned int request_texture_download(RID texture_rid, unsigned int layer);
	// Returns an empty array if the download failed.
	PackedByteArray take_downloaded_data(unsigned int slot);
	// Forgets all downloads. Called by the runner after each batch.
	static void clear_downloads();
};

class IGPUTask {
public:
	virtual ~IGPUTask() {}

	virtual unsigned int get_required_shared_output_buffer_size() const {
		return 0;
	}

	virtual void prepare(GPUTaskContext &ctx) = 0;
	virtual void collect(GPUTaskContext &ctx) = 0;
};

// Runs tasks that schedules compute shaders and collects their results.
class GPUTaskRunner {
public:
	GPUTaskRunner();
	~GPUTaskRunner();

	void start();
	void stop();
	void push(IGPUTask *task);
	unsigned int get_pending_task_count() const;
	bool is_running() const;
	// True if the runner was started and could create a RenderingDevice. When false, pushed tasks are deleted without
	// running, so callers needing results must use a CPU path instead.
	bool has_device() const;

private:
	void thread_func();

	RenderingDevice *_rendering_device = nullptr;
	// mutable Mutex _rendering_device_ptr_mutex;

	GPUStorageBufferPool _storage_buffer_pool;
	BaseGPUResources _base_resources;

	// Queue of tasks to run. They will be run in the order they were submitted.
	StdVector<IGPUTask *> _shared_tasks;
	Mutex _mutex;
	Semaphore _semaphore;
	// Using a thread because so far it looks like the only way to submit and receive data with RenderingDevice is to
	// block the calling thread and wait for the graphics card...
	// Since we already have a thread pool, this thread is supposed to be mostly sleeping or waiting.
	Thread _thread;
	// Written by `start`/`stop` and read by the thread
	std::atomic_bool _running{ false };
	// Set by the thread once it tried to create its RenderingDevice. Read and written under `_mutex` when it matters
	// for queued tasks.
	enum DeviceState : uint8_t { DEVICE_PENDING, DEVICE_AVAILABLE, DEVICE_UNAVAILABLE };
	std::atomic<DeviceState> _device_state{ DEVICE_PENDING };
	// Posted by the thread once `_device_state` is no longer pending
	Semaphore _device_init_semaphore;
	std::atomic_uint32_t _pending_count = 0;
};

} // namespace zylann::voxel

#endif // VOXEL_GPU_TASK_RUNNER_H
