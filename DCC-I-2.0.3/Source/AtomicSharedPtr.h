#pragma once

#include <atomic>
#include <memory>
#include <utility>

// C++20 mode alone does not guarantee atomic<shared_ptr> library support.
// Use the specialization where available and the C++11 atomic shared-pointer
// functions otherwise (including Apple's libc++). Both preserve ownership and
// the caller's memory ordering. This cache is not used by the audio callback.
template <typename T>
class AtomicSharedPtr final
{
public:
    AtomicSharedPtr() noexcept = default;
    AtomicSharedPtr (const AtomicSharedPtr&) = delete;
    AtomicSharedPtr& operator= (const AtomicSharedPtr&) = delete;

    void store (std::shared_ptr<T> value,
                std::memory_order order = std::memory_order_seq_cst) noexcept
    {
#if defined (__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        pointer.store (std::move (value), order);
#else
        std::atomic_store_explicit (&pointer, std::move (value), order);
#endif
    }

    std::shared_ptr<T> load (std::memory_order order = std::memory_order_seq_cst) const noexcept
    {
#if defined (__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return pointer.load (order);
#else
        return std::atomic_load_explicit (&pointer, order);
#endif
    }

private:
#if defined (__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
    std::atomic<std::shared_ptr<T>> pointer;
#else
    std::shared_ptr<T> pointer;
#endif
};
