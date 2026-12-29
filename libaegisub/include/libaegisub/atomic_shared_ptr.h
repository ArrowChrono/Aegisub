#pragma once

#include <atomic>
#include <memory>
#include <utility>

namespace agi {
#ifdef __cpp_lib_atomic_shared_ptr
template <class T>
using AtomicSharedPtr = std::atomic<std::shared_ptr<T>>;
#else
// libc++ 23 only provides the shared_ptr free functions. Keep all accesses
// atomic and prevent implicit copies of the publication slot.
template <class T>
class AtomicSharedPtr {
	std::shared_ptr<T> value;

	public:
	explicit AtomicSharedPtr(std::shared_ptr<T> initial = {}) noexcept : value(std::move(initial)) {}
	AtomicSharedPtr(AtomicSharedPtr const&) = delete;
	AtomicSharedPtr& operator=(AtomicSharedPtr const&) = delete;

	std::shared_ptr<T> load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
		return std::atomic_load_explicit(&value, order);
	}

	void store(std::shared_ptr<T> next, std::memory_order order = std::memory_order_seq_cst) noexcept {
		std::atomic_store_explicit(&value, std::move(next), order);
	}
};
#endif
}
