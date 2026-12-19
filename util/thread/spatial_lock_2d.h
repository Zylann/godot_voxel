#ifndef ZN_SPATIAL_LOCK_2D_H
#define ZN_SPATIAL_LOCK_2D_H

#include "../containers/std_vector.h"
#include "../errors.h"
#include "../math/box_bounds_2i.h"
#include "thread.h"
#include <condition_variable>
#include <mutex>

#ifdef TOOLS_ENABLED
#define ZN_SPATIAL_LOCK_2D_CHECKS
#endif

namespace zylann::voxel {

// TODO Use template? This is a copy of the 3D version with 2 instead of 3.

// Locking on a large voxel data structure can be done with this, instead of putting RWLocks on every chunk or
// every octree node. This also reduces the amount of required mutexes considerably (that matters on some platforms with
// low limits; it also reduces memory usage, as mutex implementations can occupy a lot of bytes).
//
// Some methods allow to `try` locking areas. They should be used in contextes where blocking is worse than
// delaying operations. Such contextes may then postpone their work, or cancel it. If that's not possible, then it
// has to wait, or run outside of the main thread to maintain app responsivity.
//
// Do not try to lock more than one box at the same time before doing your task. If another thread does so,
// it could end up in a deadlock depending in the order it happens.
class SpatialLock2D {
public:
	enum Mode { //
		MODE_READ = 0,
		MODE_WRITE = 1
	};

	struct Box {
		BoxBounds2i bounds;
		Mode mode;
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
		Thread::ID thread_id;
#endif
	};

	SpatialLock2D();

	~SpatialLock2D() {
		ZN_ASSERT_RETURN(_boxes.size() == 0);
	}

	bool try_lock_read(const BoxBounds2i &box) {
		std::lock_guard<std::mutex> lock(_boxes_mutex);
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
		ZN_ASSERT_RETURN_V_MSG(!is_held_by_caller(), false, "Locking two areas from the same threads is not allowed");
#endif
		if (can_lock_for_read(box)) {
			add_box(box, MODE_READ);
			return true;
		}
		return false;
	}

	void lock_read(const BoxBounds2i &box) {
		std::unique_lock<std::mutex> lock(_boxes_mutex);
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
		check_not_held_by_caller();
#endif
		if (!can_lock_for_read(box)) {
			++_waiter_count;
			_condition.wait(lock, [this, &box]() { return can_lock_for_read(box); });
			--_waiter_count;
		}
		add_box(box, MODE_READ);
	}

	inline void unlock_read(const BoxBounds2i &box) {
		unlock(box, MODE_READ);
	}

	bool try_lock_write(const BoxBounds2i &box) {
		std::lock_guard<std::mutex> lock(_boxes_mutex);
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
		ZN_ASSERT_RETURN_V_MSG(!is_held_by_caller(), false, "Locking two areas from the same threads is not allowed");
#endif
		if (can_lock_for_write(box)) {
			add_box(box, MODE_WRITE);
			return true;
		}
		return false;
	}

	void lock_write(const BoxBounds2i &box) {
		std::unique_lock<std::mutex> lock(_boxes_mutex);
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
		check_not_held_by_caller();
#endif
		if (!can_lock_for_write(box)) {
			++_waiter_count;
			_condition.wait(lock, [this, &box]() { return can_lock_for_write(box); });
			--_waiter_count;
		}
		add_box(box, MODE_WRITE);
	}

	inline void unlock_write(const BoxBounds2i &box) {
		unlock(box, MODE_WRITE);
	}

	inline int get_locked_boxes_count() const {
		std::lock_guard<std::mutex> lock(_boxes_mutex);
		return _boxes.size();
	}

	// Scoped helpers

	struct Read {
		Read(SpatialLock2D &p_locker, const BoxBounds2i p_box) : locker(p_locker), box(p_box) {
			locker.lock_read(box);
		}
		~Read() {
			locker.unlock_read(box);
		}
		SpatialLock2D &locker;
		const BoxBounds2i box;
	};

	struct Write {
		Write(SpatialLock2D &p_locker, const BoxBounds2i p_box) : locker(p_locker), box(p_box) {
			locker.lock_write(box);
		}
		~Write() {
			locker.unlock_write(box);
		}
		SpatialLock2D &locker;
		const BoxBounds2i box;
	};

	struct UnlockWriteOnScopeExit {
		UnlockWriteOnScopeExit(SpatialLock2D &p_locker, const BoxBounds2i p_box) : locker(p_locker), box(p_box) {}
		~UnlockWriteOnScopeExit() {
			locker.unlock_write(box);
		}
		SpatialLock2D &locker;
		const BoxBounds2i box;
	};

	struct UnlockReadOnScopeExit {
		UnlockReadOnScopeExit(SpatialLock2D &p_locker, const BoxBounds2i p_box) : locker(p_locker), box(p_box) {}
		~UnlockReadOnScopeExit() {
			locker.unlock_read(box);
		}
		SpatialLock2D &locker;
		const BoxBounds2i box;
	};

private:
	// All private methods expect `_boxes_mutex` to be locked.

	inline void add_box(const BoxBounds2i &box, Mode mode) {
		_boxes.push_back(
				Box{ box,
					 mode,
#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
					 Thread::get_caller_id()
#endif
				}
		);
	}

#ifdef ZN_SPATIAL_LOCK_2D_CHECKS
	// Each thread can lock only one box at a time, otherwise there can be deadlocks depending on the order of
	// locks. For example:
	// - Thread 1 locks A
	// - Thread 2 locks B
	// - Thread 1 locks B, but blocks because it is already locked
	// - Thread 2 locks A, but blocks because it is already locked:
	//   This is a deadlock.
	// Note: this is not true if threads only lock for reading, but if we didn't ever write we'd not use locks.
	// Note: this is also not true if threads use `try_lock` instead!
	bool is_held_by_caller() const {
		const Thread::ID thread_id = Thread::get_caller_id();
		for (const Box &existing_box : _boxes) {
			if (existing_box.thread_id == thread_id) {
				return true;
			}
		}
		return false;
	}

	// A blocking lock from a thread that already holds a box would wait for itself forever. Fail clearly instead.
	void check_not_held_by_caller() const {
		if (is_held_by_caller()) {
			ZN_CRASH_MSG("Locking two areas from the same thread is not allowed, this would wait forever");
		}
	}
#endif

	bool can_lock_for_read(const BoxBounds2i &box) const {
		for (const Box &existing_box : _boxes) {
			if (existing_box.mode == MODE_WRITE && existing_box.bounds.intersects(box)) {
				return false;
			}
		}
		return true;
	}

	bool can_lock_for_write(const BoxBounds2i &box) const {
		for (const Box &existing_box : _boxes) {
			if (existing_box.bounds.intersects(box)) {
				return false;
			}
		}
		return true;
	}

	void remove_box(const BoxBounds2i &box, Mode mode);

	void unlock(const BoxBounds2i &box, Mode mode) {
		bool has_waiters;
		{
			std::lock_guard<std::mutex> lock(_boxes_mutex);
			remove_box(box, mode);
			has_waiters = _waiter_count > 0;
		}
		// Wake every waiter, since we don't know which of them wait on a box intersecting this one. Each re-checks its
		// own box. There are few boxes and few waiters, so this is cheap, and unlike a counting semaphore, no wake-up
		// is lost on the wrong waiter or accumulated while nobody waits.
		if (has_waiters) {
			_condition.notify_all();
		}
	}

	// List of boxes currently locked.
	// In practice, each thread can lock up to 1 box at once (maybe a few more in rare cases that would allow it), so
	// there won't be many boxes to store.
	StdVector<Box> _boxes;
	// This mutex is supposed to be locked for very small periods of time, just to lookup, add or remove boxes.
	// The long-period locking states are the boxes themselves.
	mutable std::mutex _boxes_mutex;
	// Waited on when a blocking lock fails, and notified when a box is unlocked while threads wait.
	std::condition_variable _condition;
	// Number of threads waiting on `_condition`. Guarded by `_boxes_mutex`.
	unsigned int _waiter_count = 0;
};

} // namespace zylann::voxel

#endif // ZN_SPATIAL_LOCK_2D_H
