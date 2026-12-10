#include "allocation_counter.hpp"

#include <cstdlib>
#include <new>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace {

thread_local std::size_t* counting = nullptr;

std::size_t at_least_one(std::size_t size) noexcept { return size == 0 ? 1 : size; }

// NOLINTBEGIN(cppcoreguidelines-no-malloc) Justification: this is the global allocator.
void* take_plain(std::size_t size) noexcept { return std::malloc(at_least_one(size)); }

void give_plain(void* memory) noexcept { std::free(memory); }

void* take_aligned(std::size_t size, std::align_val_t alignment) noexcept
{
    const auto boundary = static_cast<std::size_t>(alignment);
#if defined(_WIN32)
    return _aligned_malloc(at_least_one(size), boundary);
#else
    return std::aligned_alloc(boundary, (at_least_one(size) + boundary - 1) / boundary * boundary);
#endif
}

void give_aligned(void* memory) noexcept
{
#if defined(_WIN32)
    _aligned_free(memory);
#else
    std::free(memory);
#endif
}
// NOLINTEND(cppcoreguidelines-no-malloc)

void* counted(std::size_t size)
{
    if (counting != nullptr) { ++*counting; }
    if (void* memory = take_plain(size)) { return memory; }
    throw std::bad_alloc();
}

void* aligned(std::size_t size, std::align_val_t alignment)
{
    if (void* memory = take_aligned(size, alignment)) { return memory; }
    throw std::bad_alloc();
}

} // namespace

namespace qvn::testing {

AllocationCount::AllocationCount() noexcept { counting = &made_; }

AllocationCount::~AllocationCount() { counting = nullptr; }

std::size_t AllocationCount::made() const noexcept { return made_; }

} // namespace qvn::testing

void* operator new(std::size_t size) { return counted(size); }
void* operator new[](std::size_t size) { return counted(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return take_plain(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return take_plain(size); }
void* operator new(std::size_t size, std::align_val_t alignment) { return aligned(size, alignment); }
void* operator new[](std::size_t size, std::align_val_t alignment) { return aligned(size, alignment); }
void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept { return take_aligned(size, alignment); }
void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept { return take_aligned(size, alignment); }

void operator delete(void* memory) noexcept { give_plain(memory); }
void operator delete[](void* memory) noexcept { give_plain(memory); }
void operator delete(void* memory, std::size_t) noexcept { give_plain(memory); }
void operator delete[](void* memory, std::size_t) noexcept { give_plain(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { give_plain(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { give_plain(memory); }
void operator delete(void* memory, std::align_val_t) noexcept { give_aligned(memory); }
void operator delete[](void* memory, std::align_val_t) noexcept { give_aligned(memory); }
void operator delete(void* memory, std::size_t, std::align_val_t) noexcept { give_aligned(memory); }
void operator delete[](void* memory, std::size_t, std::align_val_t) noexcept { give_aligned(memory); }
void operator delete(void* memory, std::align_val_t, const std::nothrow_t&) noexcept { give_aligned(memory); }
void operator delete[](void* memory, std::align_val_t, const std::nothrow_t&) noexcept { give_aligned(memory); }
