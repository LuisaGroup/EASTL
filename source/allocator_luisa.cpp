//
// Created by Mike Smith on 2021/12/24.
//

#include <EASTL/allocator.h>
#include <EASTL/internal/config.h>
#ifdef EASTL_MIMALLOC_ENABLED
#include <mimalloc.h>
#endif
#include <atomic>
#include <cstdlib>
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
// Note on the alignment of a reallocated block (a residual limitation of reallocate(void*, size_t)):
// _aligned_realloc() stores the alignment it is given in the new block header, so the result is
// always safe to release with _aligned_free(), but when the CRT has to move the block it only
// re-aligns to EASTL_SYSTEM_ALLOCATOR_MIN_ALIGNMENT. A block that came from
// allocate(n, alignment, offset, flags) with a larger alignment (alignas(32/64/128) types) therefore
// loses that over-alignment. This cannot be repaired in reallocate(): it has no alignment parameter
// and the CRT offers no way to query the alignment of an existing block. Callers that know the
// alignment must allocate a new block with it and copy the payload (see allocator::reallocate's
// comment in allocator.h); allocator::reallocate() asserts the minimum alignment in debug builds so
// the loss is at least detectable.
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
// See the note on the Windows branch above: std::realloc() keeps the block free()-compatible but
// only guarantees the default malloc alignment, not the alignment it was allocated with.
#endif
	namespace detail
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		/// CustomAllocFunctions
		///
		/// The four hooks installed by allocator::set_custom_malloc(). They are published as one
		/// immutable record through a single atomic pointer, so a concurrent allocate()/deallocate()
		/// can never pair the new free() with the old malloc() (which would be immediate heap
		/// corruption) and pays exactly one acquire load -- a plain mov on x86-64 -- per operation.
		struct CustomAllocFunctions
		{
			void* (*mpfnMalloc)(size_t /*size*/);
			void* (*mpfnAlignedMalloc)(size_t /*alignment*/, size_t /*size*/);
			void (*mpfnFree)(void* /*ptr*/);
			void* (*mpfnRealloc)(void* /*ptr*/, size_t /*size*/);
		};

		/// The state before any set_custom_malloc() call: all hooks null, which is exactly what the
		/// previous implementation's null function pointers meant.
		static CustomAllocFunctions gDefaultCustomAllocFunctions = {nullptr, nullptr, nullptr, nullptr};

		/// Published record; always non-null (see above), so readers never need a null check.
		static std::atomic<const CustomAllocFunctions*> gpCustomAllocFunctions{&gDefaultCustomAllocFunctions};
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
		// EASTL's custom malloc not enabled: there is no publication scheme to install into.
		EA_UNUSED(custom_malloc);
		EA_UNUSED(custom_aligned_malloc);
		EA_UNUSED(custom_free);
		EA_UNUSED(custom_realloc);
		std::abort();
#else
		// Publish the four hooks as one record. The record is intentionally never freed: a thread that
		// already loaded the previous one must keep being able to finish its allocation with it.
		detail::CustomAllocFunctions* pFunctions =
		    static_cast<detail::CustomAllocFunctions*>(std::malloc(sizeof(detail::CustomAllocFunctions)));
		if(pFunctions == nullptr)
			std::abort(); // cannot publish a consistent set of hooks
		pFunctions->mpfnMalloc        = custom_malloc;
		pFunctions->mpfnAlignedMalloc = custom_aligned_malloc;
		pFunctions->mpfnFree          = custom_free;
		pFunctions->mpfnRealloc       = custom_realloc;
		detail::gpCustomAllocFunctions.store(pFunctions, std::memory_order_release);
#endif
	}
	auto allocator::get_custom_malloc() -> CustomAlloc
	{
#ifndef EASTL_CUSTOM_MALLOC_ENABLED
		// EASTL's custom malloc not enabled.
		std::abort();
#else
		const detail::CustomAllocFunctions* pFunctions =
		    detail::gpCustomAllocFunctions.load(std::memory_order_acquire);
		return CustomAlloc{pFunctions->mpfnMalloc, pFunctions->mpfnAlignedMalloc, pFunctions->mpfnFree,
		                   pFunctions->mpfnRealloc};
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
		void* pResult;
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		pResult = detail::gpCustomAllocFunctions.load(std::memory_order_acquire)->mpfnRealloc(originPtr, n);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		pResult = mi_realloc_aligned(originPtr, n, EASTL_ALLOCATOR_MIN_ALIGNMENT);
#else
		pResult = EASTL_CRT_REALLOC(originPtr, n);
#endif
#endif
		// See the note on EASTL_CRT_REALLOC(): the block must at least keep the alignment this
		// allocator promises. Over-alignment above it cannot be preserved here because reallocate()
		// has no alignment parameter and the CRT cannot report the alignment of an existing block.
		EASTL_ASSERT((pResult == nullptr) ||
		             ((reinterpret_cast<uintptr_t>(pResult) % (uintptr_t)EASTL_ALLOCATOR_MIN_ALIGNMENT) == 0));
		(void)pResult;
		return pResult;
	}

	void* allocator::allocate(size_t n, int /* flags */)
	{
#ifdef EASTL_CUSTOM_MALLOC_ENABLED
		// A single acquire load of the published record: the four hooks always belong to the same
		// set_custom_malloc() call (see detail::CustomAllocFunctions).
		return detail::gpCustomAllocFunctions.load(std::memory_order_acquire)->mpfnMalloc(n);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		return mi_malloc_aligned(n, EASTL_ALLOCATOR_MIN_ALIGNMENT);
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
		return detail::gpCustomAllocFunctions.load(std::memory_order_acquire)->mpfnAlignedMalloc(alignment, n);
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
		detail::gpCustomAllocFunctions.load(std::memory_order_acquire)->mpfnFree(p);
#else
#ifdef EASTL_MIMALLOC_ENABLED
		mi_free(p);
#else
		EASTL_CRT_FREE(p);
#endif
#endif
	}

} // namespace eastl