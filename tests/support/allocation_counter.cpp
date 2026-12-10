#include "allocation_counter.hpp"

#include <cstdlib>
#include <new>

namespace {

thread_local std::size_t* counting = nullptr;

void* take(std::size_t size)
{
    if (counting != nullptr) { ++*counting; }
    // NOLINTNEXTLINE(cppcoreguidelines-no-malloc) Justification: this is the global allocator.
    if (void* memory = std::malloc(size == 0 ? 1 : size)) { return memory; }
    throw std::bad_alloc();
}

} // namespace

namespace qvn::testing {

AllocationCount::AllocationCount() noexcept { counting = &made_; }

AllocationCount::~AllocationCount() { counting = nullptr; }

std::size_t AllocationCount::made() const noexcept { return made_; }

} // namespace qvn::testing

void* operator new(std::size_t size) { return take(size); }
void* operator new[](std::size_t size) { return take(size); }
// NOLINTBEGIN(cppcoreguidelines-no-malloc) Justification: this is the global allocator.
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }
// NOLINTEND(cppcoreguidelines-no-malloc)
