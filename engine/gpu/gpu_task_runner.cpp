#include "gpu_task_runner.h"
#include "../../util/dstack.h"
#include "../../util/errors.h"
#include "../../util/godot/classes/rd_sampler_state.h"
#include "../../util/godot/classes/rendering_device.h"
#include "../../util/godot/classes/rendering_server.h"
#include "../../util/godot/core/callable_mp.h"
#include "../../util/math/funcs.h"
#include "../../util/memory/memory.h"
#include "../../util/profiling.h"

#include "../../shaders/shaders.h"

namespace zylann::voxel {

namespace {

// Results of asynchronous downloads. Only accessed from the thread owning the RenderingDevice, which is where Godot
// invokes download callbacks (during `sync`).
thread_local StdVector<PackedByteArray> tls_downloads;

void on_download_completed(PackedByteArray data, int64_t slot) {
	ZN_ASSERT_RETURN(slot >= 0 && static_cast<size_t>(slot) < tls_downloads.size());
	tls_downloads[slot] = data;
}

} // namespace

unsigned int GPUTaskContext::request_buffer_download(
		RID buffer_rid,
		unsigned int offset_bytes,
		unsigned int size_bytes
) {
	const unsigned int slot = tls_downloads.size();
	tls_downloads.push_back(PackedByteArray());
	const Error err = rendering_device.buffer_get_data_async(
			buffer_rid, callable_mp_static(&on_download_completed).bind(slot), offset_bytes, size_bytes
	);
	ZN_ASSERT(err == OK);
	return slot;
}

unsigned int GPUTaskContext::request_texture_download(RID texture_rid, unsigned int layer) {
	const unsigned int slot = tls_downloads.size();
	tls_downloads.push_back(PackedByteArray());
	const Error err = rendering_device.texture_get_data_async(
			texture_rid, layer, callable_mp_static(&on_download_completed).bind(slot)
	);
	ZN_ASSERT(err == OK);
	return slot;
}

PackedByteArray GPUTaskContext::take_downloaded_data(unsigned int slot) {
	ZN_ASSERT_RETURN_V(slot < tls_downloads.size(), PackedByteArray());
	PackedByteArray data = tls_downloads[slot];
	tls_downloads[slot] = PackedByteArray();
	return data;
}

void GPUTaskContext::clear_downloads() {
	tls_downloads.clear();
}

GPUTaskRunner::GPUTaskRunner() {}

GPUTaskRunner::~GPUTaskRunner() {
	stop();

	// There shouldn't be any tasks at this point, we delete them in the thread before destroying the RenderingDevice.
	// But in theory nothing prevents tasks from being added yet after that...
	for (IGPUTask *task : _shared_tasks) {
		ZN_DELETE(task);
	}
}

void GPUTaskRunner::start() {
	ZN_ASSERT(!_running);
	ZN_PRINT_VERBOSE("Starting GPUTaskRunner");
	_running = true;
	_device_state = DEVICE_PENDING;
	_thread.start(
			[](void *p_userdata) {
				GPUTaskRunner *runner = static_cast<GPUTaskRunner *>(p_userdata);
				runner->thread_func();
			},
			this
	);
	// Wait until the thread knows whether it has a device, so `has_device()` gives a definite answer from now on.
	// Otherwise callers would pick the CPU or GPU path depending on timing, and the two can give slightly different
	// results.
	_device_init_semaphore.wait();
}

void GPUTaskRunner::stop() {
	if (!_running) {
		ZN_PRINT_VERBOSE("GPUTaskRunner::stop() was called but it wasn't running.");
		return;
	}
	_running = false;
	_semaphore.post();
	_thread.wait_to_finish();
	_device_state = DEVICE_PENDING;
}

bool GPUTaskRunner::is_running() const {
	return _running;
}

bool GPUTaskRunner::has_device() const {
	return _device_state == DEVICE_AVAILABLE;
}

void GPUTaskRunner::push(IGPUTask *task) {
	ZN_ASSERT_RETURN(task != nullptr);
	MutexLock mlock(_mutex);
	if (_device_state == DEVICE_UNAVAILABLE) {
		// Nothing would ever run it. Tasks that only release or update GPU resources have nothing to do without a
		// device. Tasks whose results are awaited must not be pushed in this case (see `has_device`).
		ZN_DELETE(task);
		return;
	}
	_shared_tasks.push_back(task);
	_semaphore.post();
	++_pending_count;
}

unsigned int GPUTaskRunner::get_pending_task_count() const {
	return _pending_count;
}

// RenderingDevice *GPUTaskRunner::get_rendering_device() const {
// 	MutexLock mlock(_rendering_device_ptr_mutex);
// 	return _rendering_device;
// }

void GPUTaskRunner::thread_func() {
	ZN_PROFILE_SET_THREAD_NAME("Voxel GPU tasks");
	ZN_DSTACK();

	{
		ZN_PRINT_VERBOSE("Creating Voxel RenderingDevice");
		// MutexLock mlock(_rendering_device_ptr_mutex);
		// We have to create this RenderingDevice in the same thread where we'll use it in, because otherwise it
		// triggers errors from threading guards in some of its methods.
		// This in turn affects a lot of other design decisions regarding how we manage resources with it...
		_rendering_device = RenderingServer::get_singleton()->create_local_rendering_device();
	}

	if (_rendering_device == nullptr) {
		ZN_PRINT_VERBOSE("Could not create local RenderingDevice, GPU functionality won't be supported.");
		{
			MutexLock mlock(_mutex);
			_device_state = DEVICE_UNAVAILABLE;
			// Tasks pushed before we knew. They can't run.
			for (IGPUTask *task : _shared_tasks) {
				ZN_DELETE(task);
			}
			_shared_tasks.clear();
			_pending_count = 0;
		}
		_device_init_semaphore.post();
		return;
	}

	_device_state = DEVICE_AVAILABLE;
	_device_init_semaphore.post();

	_storage_buffer_pool.set_rendering_device(_rendering_device);
	_base_resources.load(*_rendering_device);

	StdVector<IGPUTask *> tasks;

	// We use a common output buffer for tasks that need to download results back to the CPU,
	// because a single download is cheaper than multiple ones.
	RID shared_output_storage_buffer_rid;
	unsigned int shared_output_storage_buffer_capacity = 0;
	struct SBRange {
		unsigned int position;
		unsigned int size;
	};
	StdVector<SBRange> shared_output_storage_buffer_segments;

	// Godot does not support async compute, so in order to get results from a compute shader, the only way is to sync
	// with the device, waiting for everything to complete. So instead of running one shader at a time, we run a few of
	// them.
	// It's also unclear how much to execute per frame.
	// 4 tasks was good enough on an nVidia 1060 for detail rendering, but for tasks with different costs it might need
	// different quota to prevent rendering slowdowns...
	const unsigned int batch_count = 16;

	while (_running) {
		{
			MutexLock mlock(_mutex);
			tasks = std::move(_shared_tasks);
		}
		if (tasks.size() == 0) {
			_semaphore.wait();
			continue;
		}

		ZN_ASSERT(_rendering_device != nullptr);
		GPUTaskContext ctx(*_rendering_device, _storage_buffer_pool, _base_resources);

		for (size_t begin_index = 0; begin_index < tasks.size(); begin_index += batch_count) {
			ZN_PROFILE_SCOPE_NAMED("Batch");

			const size_t end_index = math::min(begin_index + batch_count, tasks.size());

			unsigned int required_shared_output_buffer_size = 0;
			shared_output_storage_buffer_segments.clear();

			// Get how much data we'll want to download from the GPU for this batch
			for (size_t i = begin_index; i < end_index; ++i) {
				IGPUTask *task = tasks[i];
				const unsigned size = task->get_required_shared_output_buffer_size();
				// TODO Should we pad sections with some kind of alignment?
				shared_output_storage_buffer_segments.push_back(SBRange{ required_shared_output_buffer_size, size });
				required_shared_output_buffer_size += size;
			}

			// Make sure we allocate a storage buffer that can contain all output data in this batch
			if (required_shared_output_buffer_size > shared_output_storage_buffer_capacity) {
				ZN_PROFILE_SCOPE_NAMED("Resize shared output buffer");
				if (shared_output_storage_buffer_rid.is_valid()) {
					godot::free_rendering_device_rid(ctx.rendering_device, shared_output_storage_buffer_rid);
				}
				// TODO Resize to some multiplier above?
				shared_output_storage_buffer_rid =
						ctx.rendering_device.storage_buffer_create(required_shared_output_buffer_size);
				shared_output_storage_buffer_capacity = required_shared_output_buffer_size;
				ZN_ASSERT_CONTINUE(shared_output_storage_buffer_rid.is_valid());
			}

			ctx.shared_output_buffer_rid = shared_output_storage_buffer_rid;

			// Prepare tasks
			for (size_t i = begin_index; i < end_index; ++i) {
				ZN_PROFILE_SCOPE_NAMED("GPU Task Prepare");

				const SBRange range = shared_output_storage_buffer_segments[i - begin_index];
				ctx.shared_output_buffer_begin = range.position;
				ctx.shared_output_buffer_size = range.size;

				IGPUTask *task = tasks[i];
				task->prepare(ctx);
			}

			// Request the shared output download now, so it completes as part of the sync below instead of requiring
			// another round trip to the device.
			unsigned int shared_output_download_slot = 0;
			const bool download_shared_output =
					required_shared_output_buffer_size > 0 && shared_output_storage_buffer_rid.is_valid();
			if (download_shared_output) {
				ZN_PROFILE_SCOPE_NAMED("Request shared output buffer download");
				shared_output_download_slot = ctx.request_buffer_download(
						shared_output_storage_buffer_rid, 0, required_shared_output_buffer_size
				);
			}

			// Submit work and wait for completion
			{
				ZN_PROFILE_SCOPE_NAMED("RD Submit");
				ctx.rendering_device.submit();
			}
			{
				ZN_PROFILE_SCOPE_NAMED("RD Sync");
				ctx.rendering_device.sync();
			}

			// Data downloaded from shared buffer
			if (download_shared_output) {
				ctx.downloaded_shared_output_data = ctx.take_downloaded_data(shared_output_download_slot);
				ZN_ASSERT(
						ctx.downloaded_shared_output_data.size() ==
						static_cast<int64_t>(required_shared_output_buffer_size)
				);
			}

			// Collect results and complete tasks
			for (size_t i = begin_index; i < end_index; ++i) {
				ZN_PROFILE_SCOPE_NAMED("GPU Task Collect");

				const SBRange range = shared_output_storage_buffer_segments[i - begin_index];
				ctx.shared_output_buffer_begin = range.position;
				ctx.shared_output_buffer_size = range.size;

				IGPUTask *task = tasks[i];
				task->collect(ctx);
				ZN_DELETE(task);
				--_pending_count;
			}

			ctx.downloaded_shared_output_data = PackedByteArray();
			GPUTaskContext::clear_downloads();
		}

		tasks.clear();
	}

	ZN_ASSERT(tasks.size() == 0);

	// Cleanup

	if (shared_output_storage_buffer_rid.is_valid()) {
		godot::free_rendering_device_rid(*_rendering_device, shared_output_storage_buffer_rid);
	}

	{
		MutexLock mlock(_mutex);
		for (IGPUTask *task : _shared_tasks) {
			ZN_DELETE(task);
		}
	}

	_base_resources.clear(*_rendering_device);

	if (is_verbose_output_enabled()) {
		_storage_buffer_pool.debug_print();
	}

	_storage_buffer_pool.clear();
	_storage_buffer_pool.set_rendering_device(nullptr);

	{
		ZN_PRINT_VERBOSE("Freeing Voxel RenderingDevice");
		// MutexLock mlock(_rendering_device_ptr_mutex);
		memdelete(_rendering_device);
		_rendering_device = nullptr;
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void BaseGPUResources::load(RenderingDevice &rd) {
	ZN_PROFILE_SCOPE();
	{
		ZN_PROFILE_SCOPE_NAMED("Base Compute Shaders");

		ZN_PRINT_VERBOSE("Loading VoxelEngine shaders");

		dilate_normalmap_shader.load_from_glsl(rd, g_dilate_normalmap_shader, "zylann.voxel.dilate_normalmap");
		detail_gather_hits_shader.load_from_glsl(rd, g_detail_gather_hits_shader, "zylann.voxel.detail_gather_hits");
		detail_normalmap_shader.load_from_glsl(rd, g_detail_normalmap_shader, "zylann.voxel.detail_normalmap_shader");

		detail_modifier_sphere_shader.load_from_glsl(
				rd,
				String(g_detail_modifier_shader_template_0) + String(g_modifier_sphere_shader_snippet) +
						String(g_detail_modifier_shader_template_1),
				"zylann.voxel.detail_modifier_sphere_shader"
		);

		detail_modifier_mesh_shader.load_from_glsl(
				rd,
				String(g_detail_modifier_shader_template_0) + String(g_modifier_mesh_shader_snippet) +
						String(g_detail_modifier_shader_template_1),
				"zylann.voxel.detail_modifier_mesh_shader"
		);

		block_modifier_sphere_shader.load_from_glsl(
				rd,
				String(g_block_modifier_shader_template_0) + String(g_modifier_sphere_shader_snippet) +
						String(g_block_modifier_shader_template_1),
				"zylann.voxel.block_modifier_sphere_shader"
		);

		block_modifier_mesh_shader.load_from_glsl(
				rd,
				String(g_block_modifier_shader_template_0) + String(g_modifier_mesh_shader_snippet) +
						String(g_block_modifier_shader_template_1),
				"zylann.voxel.block_modifier_mesh_shader"
		);
	}

	{
		Ref<RDSamplerState> sampler_state;
		sampler_state.instantiate();
		// Using samplers for their interpolation features.
		// Otherwise I don't feel like there is a point in using one IMO.
		sampler_state->set_mag_filter(RenderingDevice::SAMPLER_FILTER_LINEAR);
		sampler_state->set_min_filter(RenderingDevice::SAMPLER_FILTER_LINEAR);
		filtering_sampler_rid = zylann::godot::sampler_create(rd, **sampler_state);
	}
}

void BaseGPUResources::clear(RenderingDevice &rd) {
	dilate_normalmap_shader.clear(rd);
	detail_gather_hits_shader.clear(rd);
	detail_normalmap_shader.clear(rd);
	detail_modifier_sphere_shader.clear(rd);
	detail_modifier_mesh_shader.clear(rd);
	block_modifier_sphere_shader.clear(rd);
	block_modifier_mesh_shader.clear(rd);

	zylann::godot::free_rendering_device_rid(rd, filtering_sampler_rid);
	filtering_sampler_rid = RID();
}

} // namespace zylann::voxel
