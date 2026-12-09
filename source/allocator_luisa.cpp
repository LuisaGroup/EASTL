//
// Created by Mike Smith on 2021/12/24.
//

#include <EASTL/allocator.h>
#include <EASTL/internal/config.h>
#ifdef EASTL_MIMALLOC_ENABLED
#include <mimalloc.h>
#endif
#if !defined(EASTL_MIMALLOC_ENABLED) || !defined(EASTL_CUSTOM_MALLOC_ENABLED)
#include <cstdlib>
#endif
namespace eastl
{
#ifdef _WIN32
// Note: on Windows the CRT keeps bookkeeping for _aligned_malloc() pointers, so
// a pointer that was obtained from _aligned_malloc() must be released with
// _aligned_free() (_aligned_realloc() for reallocation) and never with free() /
// realloc(). Because deallocate() and reallocate() receive no alignment
// information we cannot tell which allocation path produced a pointer, so the
// CRT fallback below always uses the aligned CRT functions.
#define EASTL_ALIGNED_ALLOC(align, size) _aligned_malloc(size, align)
#define EASTL_CRT_FREE(p) _aligned_free(p)
#define EASTL_CRT_REALLOC(p, size) _aligned_realloc(p, size, EASTL_SYSTEM_ALLOCATOR_MIN_ALIGNMENT)
#else
// posix_memalign() (unlike C11 aligned_alloc()) does not require the size to be
// a multiple of the alignment, and its result can be released with free().
static inline void* eastl_posix_memalign(size_t align, size_t size)
{
	void* p = nullptr;
	return (posix_memalign(&p, align, size) == 0) ? p : nullptr;
}
#define EASTL_ALIGNED_ALLOC(align, size) eastl_posix_memalign(align, size)
#define EASTL_CRT_FREE(p) std::free(p)
#define EASTL_CRT_REALLOC(p, size) std::realloc(p, size)
#endif
	namespace detail
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		static void* (*_custom_malloc)(size_t /*size*/) = nullptr;
		static void* (*_custom_aligned_malloc)(size_t /*alignment*/, size_t /*size*/) = nullptr;
		static void (*_custom_free)(void* /*ptr*/) = nullptr;
		static void* (*_custom_realloc)(void* /*ptr*/, size_t /*size*/) = nullptr;
		class CustomAllocSetOptions
		{
		public:
			CustomAllocSetOptions() {}
		};
		static CustomAllocSetOptions _custom_malloc_options;
#endif

// #ifdef EASTL_MIMALLOC_ENABLED
// 		class MimallocSetOptions
// 		{
// 		public:
// 			MimallocSetOptions() { mi_option_set(mi_option_allow_large_os_pages, 1); }
// 		};
// 		static MimallocSetOptions _mimalloc_set_options;
// #endif
		inline static allocator*& GetDefaultAllocatorRef() noexcept
		{
			static allocator a;
			static allocator* pa = &a;
			return pa;
		}
	} // namespace detail
	void allocator::set_custom_malloc(void* (*custom_malloc)(size_t /*size*/),
	                                  void* (*custom_aligned_malloc)(size_t /*alignment*/, size_t /*size*/),
	                                  void (*custom_free)(void* /*ptr*/),
	                                  void* (*custom_realloc)(void* /*ptr*/, size_t /*size*/))
	{
#ifndef EASTL_CUSTOM_MALLOC_ENABLED
		// EASTL's custom malloc not enabled.
		std::abort();
#else
		detail::_custom_malloc = custom_malloc;
		detail::_custom_aligned_malloc = custom_aligned_malloc;
		detail::_custom_free = custom_free;
		detail::_custom_realloc = custom_realloc;
#endif
	}
	auto allocator::get_custom_malloc() -> CustomAlloc
	{
#ifndef EASTL_CUSTOM_MALLOC_ENABLED
		// EASTL's custom malloc not enabled.
		std::abort();
#else
		return CustomAlloc{detail::_custom_malloc, detail::_custom_aligned_malloc, detail::_custom_free,
		                   detail::_custom_realloc};
#endif
	}

	EASTL_API allocator* GetDefaultAllocator() { return detail::GetDefaultAllocatorRef(); }

	EASTL_API allocator* SetDefaultAllocator(allocator* pAllocator)
	{
		allocator* const pPrevAllocator = GetDefaultAllocator();
		detail::GetDefaultAllocatorRef() = pAllocator;
		return pPrevAllocator;
	}

	void* allocator::reallocate(void* originPtr, size_t n)
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		return detail::_custom_realloc(originPtr, n);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		return mi_realloc(originPtr, n);
#else
		return EASTL_CRT_REALLOC(originPtr, n);
#endif
#endif
	}

	void* allocator::allocate(size_t n, int /* flags */)
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		return detail::_custom_malloc(n);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		return mi_malloc(n);
#else
		// Must match EASTL_CRT_FREE() below: on Windows this is _aligned_malloc().
		return EASTL_ALIGNED_ALLOC(EASTL_SYSTEM_ALLOCATOR_MIN_ALIGNMENT, n);
#endif
#endif
	}


	void* allocator::allocate(size_t n, size_t alignment, size_t offset, int flags)
	{
		// A non-zero `offset` is a request for a block whose *offset-th* byte is aligned, i.e.
		// (result + offset) % alignment == 0 for mimalloc's mi_malloc_aligned_at() and for the
		// CRT's _aligned_offset_malloc(). EASTL itself does not support it (fixed_pool_base::init()
		// documents its alignmentOffset parameter as "To do: Support alignmentOffset", and
		// eastl::allocate_memory() asserts the opposite convention, (result - offset) % alignment ==
		// 0), so there is no way to return a block that satisfies every caller. It used to be
		// asserted away only and silently ignored in release builds, which handed out a wrongly
		// aligned block; failing loudly is the only safe option left until EASTL defines a
		// convention.
		EASTL_ASSERT(offset == 0u);
		if (EASTL_UNLIKELY(offset != 0u))
		{
			return nullptr;
		}
		if (alignment <= EASTL_SYSTEM_ALLOCATOR_MIN_ALIGNMENT)
		{
			return allocate(n, flags);
		}
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		return detail::_custom_aligned_malloc(alignment, n);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		return mi_aligned_alloc(alignment, n);
#else
		return EASTL_ALIGNED_ALLOC(alignment, n);
#endif
#endif
	}
	void allocator::deallocate(void* p, size_t)
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		detail::_custom_free(p);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		mi_free(p);
#else
		EASTL_CRT_FREE(p);
#endif
#endif
	}

} // namespace eastl