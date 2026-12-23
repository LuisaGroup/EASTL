///////////////////////////////////////////////////////////////////////////////
// Copyright (c) Electronic Arts Inc. All rights reserved.
///////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// This file implements a vector (array-like container), much like the C++
// std::vector class.
// The primary distinctions between this vector and std::vector are:
//    - vector has a couple extension functions that increase performance.
//    - vector can contain objects with alignment requirements. std::vector
//      cannot do so without a bit of tedious non-portable effort.
//    - vector supports debug memory naming natively.
//    - vector is easier to read, debug, and visualize.
//    - vector is savvy to an environment that doesn't have exception handling,
//      as is sometimes the case with console or embedded environments.
//    - vector has less deeply nested function calls and allows the user to
//      enable forced inlining in debug builds in order to reduce bloat.
//    - vector<bool> is a vector of boolean values and not a bit vector.
//    - vector guarantees that memory is contiguous and that vector::iterator
//      is nothing more than a pointer to T.
//    - vector has an explicit data() method for obtaining a pointer to storage
//      which is safe to call even if the block is empty. This avoids the
//      common &v[0], &v.front(), and &*v.begin() constructs that trigger false
//      asserts in STL debugging modes.
//    - vector data is guaranteed to be contiguous.
//    - vector has a set_capacity() function which frees excess capacity.
//      The only way to do this with std::vector is via the cryptic non-obvious
//      trick of using: vector<SomeClass>(x).swap(x);
///////////////////////////////////////////////////////////////////////////////


#ifndef EASTL_VECTOR_H
#define EASTL_VECTOR_H


#include <EASTL/algorithm.h>
#include <EASTL/allocator.h>
#include <EASTL/bonus/compressed_pair.h>
#include <EASTL/initializer_list.h>
#include <EASTL/internal/config.h>
#include <EASTL/iterator.h>
#include <EASTL/memory.h>
#include <EASTL/type_traits.h>


EA_DISABLE_ALL_VC_WARNINGS()
#include <stddef.h>
#include <cstdlib> // std::abort, used by the fatal length-error path below

#include <new>

#if EASTL_EXCEPTIONS_ENABLED
#include <stdexcept> // std::out_of_range, std::length_error.
#endif
EA_RESTORE_ALL_VC_WARNINGS()

// 4530 - C++ exception handler used, but unwind semantics are not enabled. Specify /EHsc
// 4480 - nonstandard extension used: specifying underlying type for enum
// 4571 - catch(...) semantics changed since Visual C++ 7.1; structured exceptions (SEH) are no longer caught.
EA_DISABLE_VC_WARNING(4530 4480 4571);

// 4345 - Behavior change: an object of POD type constructed with an initializer of the form () will be
// default-initialized 4244 - Argument: conversion from 'int' to 'const eastl::vector<T>::value_type', possible loss of
// data 4127 - Conditional expression is constant
EA_DISABLE_VC_WARNING(4345 4244 4127);


#if defined(EA_PRAGMA_ONCE_SUPPORTED)
#pragma once // Some compilers (e.g. VC++) benefit significantly from using this. We've measured 3-4% build speed
             // improvements in apps as a result.
#endif

#if EASTL_NOMINMAX
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace eastl
{

/// EASTL_VECTOR_DEFAULT_NAME
///
/// Defines a default container name in the absence of a user-provided name.
///
#ifndef EASTL_VECTOR_DEFAULT_NAME
#define EASTL_VECTOR_DEFAULT_NAME \
	EASTL_DEFAULT_NAME_PREFIX " vector" // Unless the user overrides something, this is "EASTL vector".
#endif


/// EASTL_VECTOR_DEFAULT_ALLOCATOR
///
#ifndef EASTL_VECTOR_DEFAULT_ALLOCATOR
#define EASTL_VECTOR_DEFAULT_ALLOCATOR allocator_type(EASTL_VECTOR_DEFAULT_NAME)
#endif


	/// VectorBase
	///
	/// The reason we have a VectorBase class is that it makes exception handling
	/// simpler to implement because memory allocation is implemented entirely
	/// in this class. If a user creates a vector which needs to allocate
	/// memory in the constructor, VectorBase handles it. If an exception is thrown
	/// by the allocator then the exception throw jumps back to the user code and
	/// no try/catch code need be written in the vector or VectorBase constructor.
	/// If an exception is thrown in the vector (not VectorBase) constructor, the
	/// destructor for VectorBase will be called automatically (and free the allocated
	/// memory) before the execution jumps back to the user code.
	/// However, if the vector class were to handle both allocation and initialization
	/// then it would have no choice but to implement an explicit try/catch statement
	/// for all pathways that allocate memory. This increases code size and decreases
	/// performance and makes the code a little harder read and maintain.
	///
	/// The C++ standard (15.2 paragraph 2) states:
	///    "An object that is partially constructed or partially destroyed will
	///     have destructors executed for all its fully constructed subobjects,
	///     that is, for subobjects for which the constructor has been completed
	///     execution and the destructor has not yet begun execution."
	///
	/// The C++ standard (15.3 paragraph 11) states:
	///    "The fully constructed base classes and members of an object shall
	///     be destroyed before entering the handler of a function-try-block
	///     of a constructor or destructor for that block."
	///
	template <typename T, typename Allocator>
	struct VectorBase
	{
		typedef Allocator allocator_type;
		typedef eastl_size_t size_type;
		typedef ptrdiff_t difference_type;

#if defined(_MSC_VER) && (_MSC_VER >= 1400) && (_MSC_VER <= 1600) && \
    !EASTL_STD_CPP_ONLY // _MSC_VER of 1400 means VS2005, 1600 means VS2010. VS2012 generates errors with usage of
                        // enum:size_type.
		enum : size_type
		{ // Use Microsoft enum language extension, allowing for smaller debug symbols than using a static const. Users
		  // have been affected by this.
			npos = (size_type)-1,
			kMaxSize = (size_type)-2
		};
#else
		static const size_type npos = (size_type)-1; /// 'npos' means non-valid position or simply non-position.
		static const size_type kMaxSize =
		    (size_type)-2; /// -1 is reserved for 'npos'. It also happens to be slightly beneficial that kMaxSize is a
		                   /// value less than -1, as it helps us deal with potential integer wraparound issues.
#endif

	protected:
		T* mpBegin;
		T* mpEnd;
		eastl::compressed_pair<T*, allocator_type> mCapacityAllocator;

		T*& internalCapacityPtr() EA_NOEXCEPT { return mCapacityAllocator.first(); }
		T* const& internalCapacityPtr() const EA_NOEXCEPT { return mCapacityAllocator.first(); }
		allocator_type& internalAllocator() EA_NOEXCEPT { return mCapacityAllocator.second(); }
		const allocator_type& internalAllocator() const EA_NOEXCEPT { return mCapacityAllocator.second(); }

	public:
		VectorBase();
		VectorBase(const allocator_type& allocator);
		VectorBase(size_type n, const allocator_type& allocator);

		~VectorBase();

		const allocator_type& get_allocator() const EA_NOEXCEPT;
		allocator_type& get_allocator() EA_NOEXCEPT;
		void set_allocator(const allocator_type& allocator);

	protected:
		T* DoAllocate(size_type n);
		void DoFree(T* p, size_type n);
		size_type GetNewCapacity(size_type currentCapacity);

		/// The largest element count a vector can hold: n * sizeof(value_type) and mpBegin + n are
		/// both representable. This is what vector::max_size() returns.
		static size_type GetMaxSize() EA_NOEXCEPT;

		/// Reports an unrepresentable size request. Throws std::length_error when exceptions are
		/// enabled; otherwise it is fatal and deterministic. Reporting only through EASTL_FAIL_MSG is
		/// not enough: that macro expands to nothing in release builds, and the caller would go on to
		/// wrap its allocation size and pointer arithmetic.
		[[noreturn]] static void DoLengthError(const char* pMessage);

		/// Rejects an element count that no vector can represent. Must run before any allocation,
		/// pointer arithmetic or element construction that is derived from the count.
		static void DoValidateSize(size_type n);

		/// The capacity to allocate for a growth of nAddSize elements on top of nPrevSize existing
		/// ones: max(GetNewCapacity(nPrevSize), nPrevSize + nAddSize). A request whose sum is not
		/// representable is rejected, never clamped (see DoGetNewSize's definition).
		size_type DoGetNewSize(size_type nPrevSize, size_type nAddSize);

	}; // VectorBase


	/// vector
	///
	/// Implements a dynamic array.
	///
	template <typename T, typename Allocator = EASTLAllocatorType>
	class vector : public VectorBase<T, Allocator>
	{
		typedef VectorBase<T, Allocator> base_type;
		typedef vector<T, Allocator> this_type;

		template <class T2, class Allocator2, class U>
		friend typename vector<T2, Allocator2>::size_type erase_unsorted(vector<T2, Allocator2>& c, const U& value);
		template <class T2, class Allocator2, class P>
		friend typename vector<T2, Allocator2>::size_type erase_unsorted_if(vector<T2, Allocator2>& c, P predicate);

	public:
		typedef T value_type;
		typedef T* pointer;
		typedef const T* const_pointer;
		typedef T& reference;
		typedef const T&
		    const_reference; // Maintainer note: We want to leave iterator defined as T* -- at least in release builds
		                     // -- as this gives some algorithms an advantage that optimizers cannot get around.
		typedef T* iterator; // Note: iterator is simply T* right now, but this will likely change in the future, at
		                     // least for debug builds.
		typedef const T* const_iterator; //       Do not write code that relies on iterator being T*. The reason it will
		typedef eastl::reverse_iterator<iterator>
		    reverse_iterator; //       change in the future is that a debugging iterator system will be created.
		typedef eastl::reverse_iterator<const_iterator> const_reverse_iterator;
		typedef typename base_type::size_type size_type;
		typedef typename base_type::difference_type difference_type;
		typedef typename base_type::allocator_type allocator_type;

		using base_type::DoAllocate;
		using base_type::DoFree;
		using base_type::GetNewCapacity;
		using base_type::DoGetNewSize;
		using base_type::DoValidateSize;
		using base_type::internalAllocator;
		using base_type::internalCapacityPtr;
		using base_type::mCapacityAllocator;
		using base_type::mpBegin;
		using base_type::mpEnd;
		using base_type::npos;

	public:
		vector() EA_NOEXCEPT_IF(EA_NOEXCEPT_EXPR(EASTL_VECTOR_DEFAULT_ALLOCATOR));
		explicit vector(const allocator_type& allocator) EA_NOEXCEPT;
		explicit vector(size_type n, const allocator_type& allocator = EASTL_VECTOR_DEFAULT_ALLOCATOR);
		vector(size_type n, const value_type& value, const allocator_type& allocator = EASTL_VECTOR_DEFAULT_ALLOCATOR);
		vector(const this_type& x);
		vector(const this_type& x, const allocator_type& allocator);
		vector(this_type&& x) EA_NOEXCEPT;
		vector(this_type&& x, const allocator_type& allocator);
		vector(std::initializer_list<value_type> ilist,
		       const allocator_type& allocator = EASTL_VECTOR_DEFAULT_ALLOCATOR);

		template <typename InputIterator>
		vector(InputIterator first,
		       InputIterator last,
		       const allocator_type& allocator = EASTL_VECTOR_DEFAULT_ALLOCATOR);

		~vector();

		this_type& operator=(const this_type& x);
		this_type& operator=(std::initializer_list<value_type> ilist);
		this_type& operator=(this_type&& x) EA_NOEXCEPT;

		void swap(this_type& x) EA_NOEXCEPT;

		void assign(size_type n, const value_type& value);

		template <typename InputIterator>
		void assign(InputIterator first, InputIterator last);

		void assign(std::initializer_list<value_type> ilist);

		iterator begin() EA_NOEXCEPT;
		const_iterator begin() const EA_NOEXCEPT;
		const_iterator cbegin() const EA_NOEXCEPT;

		iterator end() EA_NOEXCEPT;
		const_iterator end() const EA_NOEXCEPT;
		const_iterator cend() const EA_NOEXCEPT;

		reverse_iterator rbegin() EA_NOEXCEPT;
		const_reverse_iterator rbegin() const EA_NOEXCEPT;
		const_reverse_iterator crbegin() const EA_NOEXCEPT;

		reverse_iterator rend() EA_NOEXCEPT;
		const_reverse_iterator rend() const EA_NOEXCEPT;
		const_reverse_iterator crend() const EA_NOEXCEPT;

		bool empty() const EA_NOEXCEPT;
		size_type size() const EA_NOEXCEPT;
		size_type size_bytes() const EA_NOEXCEPT;
		size_type capacity() const EA_NOEXCEPT;
		// The largest number of elements that can be stored: bounded both by the address space
		// (max_size() * sizeof(value_type) must fit in size_type) and by difference_type, which
		// is what size()/capacity() arithmetic (mpEnd - mpBegin) is expressed in. Returning
		// size_type's maximum here ignored sizeof(value_type), so a reserve() whose byte count
		// overflowed was accepted.
		constexpr size_type max_size() const EA_NOEXCEPT { return (size_type)eastl::numeric_limits<difference_type>::max() / sizeof(value_type); }

		void resize(size_type n, const value_type& value);
		void resize(size_type n);
		void resize_uninitialized(size_type n);
		void reserve(size_type n);
		void set_capacity(
		    size_type n =
		        base_type::npos); // Revises the capacity to the user-specified value. Resizes the container to match
		                          // the capacity if the requested capacity n is less than the current size. If n ==
		                          // npos then the capacity is reallocated (if necessary) such that capacity == size.
		void shrink_to_fit();     // C++11 function which is the same as set_capacity().

		pointer data() EA_NOEXCEPT;
		const_pointer data() const EA_NOEXCEPT;

		reference operator[](size_type n);
		const_reference operator[](size_type n) const;

		reference at(size_type n);
		const_reference at(size_type n) const;

		reference front();
		const_reference front() const;

		reference back();
		const_reference back() const;

		void push_back(const value_type& value);
		reference push_back();
		void* push_back_uninitialized(); 
		void* push_back_uninitialized(size_t count); 
		void push_back(value_type&& value);
		void pop_back();

		template <class... Args>
		iterator emplace(const_iterator position, Args&&... args);

		template <class... Args>
		requires(is_constructible_v<T, Args&&...>) reference emplace_back(Args&&... args);

		iterator insert(const_iterator position, const value_type& value);
		iterator insert(const_iterator position, size_type n, const value_type& value);
		iterator insert(const_iterator position, value_type&& value);
		iterator insert(const_iterator position, std::initializer_list<value_type> ilist);

		template <typename InputIterator>
		iterator insert(const_iterator position, InputIterator first, InputIterator last);

		iterator erase_first(const T& value);
		iterator erase_first_unsorted(
		    const T& value); // Same as erase, except it doesn't preserve order, but is faster because it simply copies
		                     // the last item in the vector over the erased position.
		reverse_iterator erase_last(const T& value);
		reverse_iterator erase_last_unsorted(
		    const T& value); // Same as erase, except it doesn't preserve order, but is faster because it simply copies
		                     // the last item in the vector over the erased position.

		iterator erase(const_iterator position);
		iterator erase(const_iterator first, const_iterator last);
		iterator erase_unsorted(
		    const_iterator position); // Same as erase, except it doesn't preserve order, but is faster because it
		                              // simply copies the last item in the vector over the erased position.

		reverse_iterator erase(const_reverse_iterator position);
		reverse_iterator erase(const_reverse_iterator first, const_reverse_iterator last);
		reverse_iterator erase_unsorted(const_reverse_iterator position);

		void clear() EA_NOEXCEPT;
		void reset_lose_memory() EA_NOEXCEPT; // This is a unilateral reset to an initially empty state. No destructors
		                                      // are called, no deallocation occurs.

		bool validate() const EA_NOEXCEPT;
		int validate_iterator(const_iterator i) const EA_NOEXCEPT;

	protected:
		// These functions do the real work of maintaining the vector. You will notice
		// that many of them have the same name but are specialized on iterator_tag
		// (iterator categories). This is because in these cases there is an optimized
		// implementation that can be had for some cases relative to others. Functions
		// which aren't referenced are neither compiled nor linked into the application.
		template <bool bMove>
		struct should_move_or_copy_tag
		{
		};
		using should_copy_tag = should_move_or_copy_tag<false>;
		using should_move_tag = should_move_or_copy_tag<true>;

		template <
		    typename ForwardIterator> // Allocates a pointer of array count n and copy-constructs it with [first,last).
		pointer DoRealloc(size_type n, ForwardIterator first, ForwardIterator last, should_copy_tag);

		template <
		    typename ForwardIterator> // Allocates a pointer of array count n and copy-constructs it with [first,last).
		pointer DoRealloc(size_type n, ForwardIterator first, ForwardIterator last, should_move_tag);

		template <typename Integer>
		void DoInit(Integer n, Integer value, true_type);

		template <typename InputIterator>
		void DoInit(InputIterator first, InputIterator last, false_type);

		template <typename InputIterator>
		void DoInitFromIterator(InputIterator first, InputIterator last, EASTL_ITC_NS::input_iterator_tag);

		template <typename ForwardIterator>
		void DoInitFromIterator(ForwardIterator first, ForwardIterator last, EASTL_ITC_NS::forward_iterator_tag);

		template <typename Integer, bool bMove>
		void DoAssign(Integer n, Integer value, true_type);

		template <typename InputIterator, bool bMove>
		void DoAssign(InputIterator first, InputIterator last, false_type);

		void DoAssignValues(size_type n, const value_type& value);

		template <typename InputIterator, bool bMove>
		void DoAssignFromIterator(InputIterator first, InputIterator last, EASTL_ITC_NS::input_iterator_tag);

		template <typename RandomAccessIterator, bool bMove>
		void DoAssignFromIterator(RandomAccessIterator first,
		                          RandomAccessIterator last,
		                          EASTL_ITC_NS::random_access_iterator_tag);

		template <typename Integer>
		void DoInsert(const_iterator position, Integer n, Integer value, true_type);

		template <typename InputIterator>
		void DoInsert(const_iterator position, InputIterator first, InputIterator last, false_type);

		template <typename InputIterator>
		void DoInsertFromIterator(const_iterator position,
		                          InputIterator first,
		                          InputIterator last,
		                          EASTL_ITC_NS::input_iterator_tag);

		template <typename BidirectionalIterator>
		void DoInsertFromIterator(const_iterator position,
		                          BidirectionalIterator first,
		                          BidirectionalIterator last,
		                          EASTL_ITC_NS::bidirectional_iterator_tag);

		void DoInsertValues(const_iterator position, size_type n, const value_type& value);

		void DoInsertValuesEnd(size_type n); // Default constructs n values
		void DoInsertValuesEnd(size_type n, const value_type& value);


		template <typename... Args>
		void DoInsertValue(const_iterator position, Args&&... args);

		template <typename... Args>
		void DoInsertValueEnd(Args&&... args);

		void DoClearCapacity();

		void DoGrow(size_type n);

		void DoSwap(this_type& x);
	}; // class vector


	///////////////////////////////////////////////////////////////////////
	// VectorBase
	///////////////////////////////////////////////////////////////////////

	template <typename T, typename Allocator>
	inline VectorBase<T, Allocator>::VectorBase()
	    : mpBegin(NULL), mpEnd(NULL), mCapacityAllocator(NULL, allocator_type(EASTL_VECTOR_DEFAULT_NAME))
	{
	}


	template <typename T, typename Allocator>
	inline VectorBase<T, Allocator>::VectorBase(const allocator_type& allocator)
	    : mpBegin(NULL), mpEnd(NULL), mCapacityAllocator(NULL, allocator)
	{
	}


	template <typename T, typename Allocator>
	inline VectorBase<T, Allocator>::VectorBase(size_type n, const allocator_type& allocator)
	    : mCapacityAllocator(allocator)
	{
		DoValidateSize(n); // before mpBegin + n is formed and before n elements are constructed
		mpBegin = DoAllocate(n);
		mpEnd = mpBegin;
		internalCapacityPtr() = mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline VectorBase<T, Allocator>::~VectorBase()
	{
		if (mpBegin)
			EASTLFree(internalAllocator(), mpBegin, (internalCapacityPtr() - mpBegin) * sizeof(T));
	}


	template <typename T, typename Allocator>
	inline const typename VectorBase<T, Allocator>::allocator_type& VectorBase<T, Allocator>::get_allocator() const
	    EA_NOEXCEPT
	{
		return internalAllocator();
	}


	template <typename T, typename Allocator>
	inline typename VectorBase<T, Allocator>::allocator_type& VectorBase<T, Allocator>::get_allocator() EA_NOEXCEPT
	{
		return internalAllocator();
	}


	template <typename T, typename Allocator>
	inline void VectorBase<T, Allocator>::set_allocator(const allocator_type& allocator)
	{
		internalAllocator() = allocator;
	}


	template <typename T, typename Allocator>
	inline T* VectorBase<T, Allocator>::DoAllocate(size_type n)
	{
		// If n is zero, then we allocate no memory and just return nullptr.
		// This is fine, as our default ctor initializes with NULL pointers.
		if (EASTL_LIKELY(n))
		{
			DoValidateSize(n); // before n * sizeof(T) is computed: the byte count must never wrap
			auto* p = (T*)allocate_memory(internalAllocator(), n * sizeof(T), EASTL_ALIGN_OF(T), 0);
			EASTL_ASSERT_MSG(p != nullptr, "the behaviour of eastl::allocators that return nullptr is not defined.");
			return p;
		}
		else
		{
			return nullptr;
		}
	}


	template <typename T, typename Allocator>
	inline void VectorBase<T, Allocator>::DoFree(T* p, size_type n)
	{
		if (p)
			EASTLFree(internalAllocator(), p, n * sizeof(T));
	}


	template <typename T, typename Allocator>
	inline typename VectorBase<T, Allocator>::size_type VectorBase<T, Allocator>::GetNewCapacity(
	    size_type currentCapacity)
	{
		// Geometric growth (currentCapacity * 1.5 + 8), saturating at GetMaxSize() so that this
		// arithmetic cannot wrap near max_size either. The result is always > currentCapacity and
		// never exceeds max_size(), so n * sizeof(T) stays representable for the caller.
		const size_type nMaxSize = GetMaxSize();
		if (EASTL_UNLIKELY(currentCapacity >= nMaxSize))
			return nMaxSize; // cannot grow geometrically any further

		const size_type growth     = currentCapacity >> 1;         // floor(currentCapacity / 2)
		const size_type nRemaining = nMaxSize - currentCapacity;   // >= 1 here
		if (EASTL_UNLIKELY((growth > nRemaining) || ((nRemaining - growth) < 8)))
			return nMaxSize; // currentCapacity + growth + 8 would exceed max_size()

		return currentCapacity + growth + 8;
	}

	template <typename T, typename Allocator>
	inline typename VectorBase<T, Allocator>::size_type VectorBase<T, Allocator>::GetMaxSize() EA_NOEXCEPT
	{
		return (size_type)(eastl::numeric_limits<difference_type>::max() / (difference_type)sizeof(T));
	}

	template <typename T, typename Allocator>
	[[noreturn]] inline void VectorBase<T, Allocator>::DoLengthError(const char* pMessage)
	{
		EA_UNUSED(pMessage); // EASTL_FAIL_MSG expands to nothing when assertions are disabled
		#if EASTL_EXCEPTIONS_ENABLED
			throw std::length_error(pMessage); // the standard behaviour for an over-long request
		#else
			EASTL_FAIL_MSG(pMessage);  // no-op unless assertions are enabled
			EASTL_DEBUG_BREAK();       // may be overridden by the user to do nothing
			std::abort();              // ... so never fall through to the caller
		#endif
	}


	template <typename T, typename Allocator>
	inline void VectorBase<T, Allocator>::DoValidateSize(size_type n)
	{
		if (EASTL_UNLIKELY(n > GetMaxSize()))
			DoLengthError("vector -- requested size is too large");
	}

	template <typename T, typename Allocator>
	inline typename VectorBase<T, Allocator>::size_type VectorBase<T, Allocator>::DoGetNewSize(
	    size_type nPrevSize, size_type nAddSize)
	{
		// Reject, never clamp: the callers of this function go on to construct nAddSize elements
		// after nPrevSize existing ones, so handing back a smaller capacity would overflow the block.
		const size_type nMaxSize = GetMaxSize();
		if (EASTL_UNLIKELY((nAddSize > nMaxSize) || (nPrevSize > (nMaxSize - nAddSize))))
			DoLengthError("vector -- requested size is too large");

		const size_type nNewSize = nPrevSize + nAddSize; // cannot wrap: validated above
		const size_type nGrowSize = GetNewCapacity(nPrevSize);
		return nGrowSize > nNewSize ? nGrowSize : nNewSize;
	}

	///////////////////////////////////////////////////////////////////////
	// vector
	///////////////////////////////////////////////////////////////////////

	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector() EA_NOEXCEPT_IF(EA_NOEXCEPT_EXPR(EASTL_VECTOR_DEFAULT_ALLOCATOR)) : base_type()
	{
		// Empty
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(const allocator_type& allocator) EA_NOEXCEPT : base_type(allocator)
	{
		// Empty
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(size_type n, const allocator_type& allocator) : base_type(n, allocator)
	{
		eastl::uninitialized_default_fill_n(mpBegin, n);
		mpEnd = mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(size_type n, const value_type& value, const allocator_type& allocator)
	    : base_type(n, allocator)
	{
		eastl::uninitialized_fill_n_ptr(mpBegin, n, value);
		mpEnd = mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(const this_type& x) : base_type(x.size(), x.internalAllocator())
	{
		mpEnd = eastl::uninitialized_copy_ptr(x.mpBegin, x.mpEnd, mpBegin);
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(const this_type& x, const allocator_type& allocator)
	    : base_type(x.size(), allocator)
	{
		mpEnd = eastl::uninitialized_copy_ptr(x.mpBegin, x.mpEnd, mpBegin);
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(this_type&& x) EA_NOEXCEPT
	    : base_type(eastl::move(x.internalAllocator())) // vector requires move-construction of allocator in this case.
	{
		DoSwap(x);
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(this_type&& x, const allocator_type& allocator) : base_type(allocator)
	{
		if (internalAllocator() == x.internalAllocator()) // If allocators are equivalent...
			DoSwap(x);
		else
		{
			// The allocators are not interchangeable, so we cannot simply steal x's buffer: we have to
			// move each element into memory that we allocate with our own allocator and then leave x
			// empty (x's buffer is released by x, with x's own allocator).
			DoInitFromIterator(eastl::make_move_iterator(x.mpBegin), eastl::make_move_iterator(x.mpEnd),
			                   EASTL_ITC_NS::random_access_iterator_tag());
			x.clear();
		}
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::vector(std::initializer_list<value_type> ilist, const allocator_type& allocator)
	    : base_type(allocator)
	{
		DoInit(ilist.begin(), ilist.end(), false_type());
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline vector<T, Allocator>::vector(InputIterator first, InputIterator last, const allocator_type& allocator)
	    : base_type(allocator)
	{
		DoInit(first, last, is_integral<InputIterator>());
	}


	template <typename T, typename Allocator>
	inline vector<T, Allocator>::~vector()
	{
		// Call destructor for the values. Parent class will free the memory.
		eastl::destruct(mpBegin, mpEnd);
	}


	template <typename T, typename Allocator>
	typename vector<T, Allocator>::this_type& vector<T, Allocator>::operator=(const this_type& x)
	{
		if (this != &x) // If not assigning to self...
		{
			// If (EASTL_ALLOCATOR_COPY_ENABLED == 1) and the current contents are allocated by an
			// allocator that's unequal to x's allocator, we need to reallocate our elements with
			// our current allocator and reallocate it with x's allocator. If the allocators are
			// equal then we can use a more optimal algorithm that doesn't reallocate our elements
			// but instead can copy them in place.

#if EASTL_ALLOCATOR_COPY_ENABLED
			bool bSlowerPathwayRequired = (internalAllocator() != x.internalAllocator());
#else
			bool bSlowerPathwayRequired = false;
#endif

			if (bSlowerPathwayRequired)
			{
				DoClearCapacity(); // Must clear the capacity instead of clear because set_capacity frees our memory,
				                   // unlike clear.

#if EASTL_ALLOCATOR_COPY_ENABLED
				internalAllocator() = x.internalAllocator();
#endif
			}

			DoAssign<const_iterator, false>(x.begin(), x.end(), eastl::false_type());
		}

		return *this;
	}


	template <typename T, typename Allocator>
	typename vector<T, Allocator>::this_type& vector<T, Allocator>::operator=(std::initializer_list<value_type> ilist)
	{
		typedef typename std::initializer_list<value_type>::iterator InputIterator;
		typedef typename eastl::iterator_traits<InputIterator>::iterator_category IC;
		DoAssignFromIterator<InputIterator, false>(
		    ilist.begin(), ilist.end(), IC()); // initializer_list has const elements and so we can't move from them.
		return *this;
	}


	template <typename T, typename Allocator>
	typename vector<T, Allocator>::this_type& vector<T, Allocator>::operator=(this_type&& x) EA_NOEXCEPT
	{
		if (this != &x)
		{
			DoClearCapacity(); // To consider: Are we really required to clear here? x is going away soon and will clear
			                   // itself in its dtor.
			swap(
			    x); // member swap handles the case that x has a different allocator than our allocator by doing a copy.
		}
		return *this;
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::assign(size_type n, const value_type& value)
	{
		DoAssignValues(n, value);
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline void vector<T, Allocator>::assign(InputIterator first, InputIterator last)
	{
		// It turns out that the C++ std::vector<int, int> specifies a two argument
		// version of assign that takes (int size, int value). These are not iterators,
		// so we need to do a template compiler trick to do the right thing.
		DoAssign<InputIterator, false>(first, last, is_integral<InputIterator>());
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::assign(std::initializer_list<value_type> ilist)
	{
		typedef typename std::initializer_list<value_type>::iterator InputIterator;
		typedef typename eastl::iterator_traits<InputIterator>::iterator_category IC;
		DoAssignFromIterator<InputIterator, false>(
		    ilist.begin(), ilist.end(), IC()); // initializer_list has const elements and so we can't move from them.
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::begin() EA_NOEXCEPT
	{
		return mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_iterator vector<T, Allocator>::begin() const EA_NOEXCEPT
	{
		return mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_iterator vector<T, Allocator>::cbegin() const EA_NOEXCEPT
	{
		return mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::end() EA_NOEXCEPT
	{
		return mpEnd;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_iterator vector<T, Allocator>::end() const EA_NOEXCEPT
	{
		return mpEnd;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_iterator vector<T, Allocator>::cend() const EA_NOEXCEPT
	{
		return mpEnd;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::rbegin() EA_NOEXCEPT
	{
		return reverse_iterator(mpEnd);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reverse_iterator vector<T, Allocator>::rbegin() const EA_NOEXCEPT
	{
		return const_reverse_iterator(mpEnd);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reverse_iterator vector<T, Allocator>::crbegin() const EA_NOEXCEPT
	{
		return const_reverse_iterator(mpEnd);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::rend() EA_NOEXCEPT
	{
		return reverse_iterator(mpBegin);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reverse_iterator vector<T, Allocator>::rend() const EA_NOEXCEPT
	{
		return const_reverse_iterator(mpBegin);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reverse_iterator vector<T, Allocator>::crend() const EA_NOEXCEPT
	{
		return const_reverse_iterator(mpBegin);
	}


	template <typename T, typename Allocator>
	bool vector<T, Allocator>::empty() const EA_NOEXCEPT
	{
		return (mpBegin == mpEnd);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::size_type vector<T, Allocator>::size() const EA_NOEXCEPT
	{
		return (size_type)(mpEnd - mpBegin);
	}
	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::size_type vector<T, Allocator>::size_bytes() const EA_NOEXCEPT
	{
		// Round-tripping the pointers through size_type was pointless (and not portable); the byte
		// size of the used range is its element count times the element size.
		return static_cast<size_type>(mpEnd - mpBegin) * sizeof(value_type);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::size_type vector<T, Allocator>::capacity() const EA_NOEXCEPT
	{
		return (size_type)(internalCapacityPtr() - mpBegin);
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::resize(size_type n, const value_type& value)
	{
		DoValidateSize(n); // 'n' is the target size; n - size() could be representable where n is not
		if (n > (size_type)(mpEnd - mpBegin)) // We expect that more often than not, resizes will be upsizes.
			DoInsertValuesEnd(n - ((size_type)(mpEnd - mpBegin)), value);
		else
		{
			eastl::destruct(mpBegin + n, mpEnd);
			mpEnd = mpBegin + n;
		}
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::resize(size_type n)
	{
		DoValidateSize(n); // 'n' is the target size; n - size() could be representable where n is not
		if (n > (size_type)(mpEnd - mpBegin)) // We expect that more often than not, resizes will be upsizes.
			DoInsertValuesEnd(n - ((size_type)(mpEnd - mpBegin)));
		else
		{
			eastl::destruct(mpBegin + n, mpEnd);
			mpEnd = mpBegin + n;
		}
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::reserve(size_type n)
	{
		// If the user wants to reduce the reserved memory, there is the set_capacity function.
		if (n > size_type(internalCapacityPtr() - mpBegin)) // If n > capacity ...
		{
			DoValidateSize(n); // reject before DoGrow() forms pNewData + n
			DoGrow(n);
		}
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::set_capacity(size_type n)
	{
		if (n != npos) // npos means "reallocate so that capacity == size"
			DoValidateSize(n); // before DoRealloc(n, ...) computes n * sizeof(T) and mpBegin + n

		if ((n == npos) || (n <= (size_type)(mpEnd - mpBegin))) // If new capacity <= size...
		{
			if (n == 0) // Very often n will be 0, and clear will be faster than resize and use less stack space.
				clear();
			else if (n < (size_type)(mpEnd - mpBegin))
				resize(n);

			shrink_to_fit();
		}
		else // Else new capacity > size.
		{
			pointer const pNewData = DoRealloc(n, mpBegin, mpEnd, should_move_tag());
			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			const ptrdiff_t nPrevSize = mpEnd - mpBegin;
			mpBegin = pNewData;
			mpEnd = pNewData + nPrevSize;
			internalCapacityPtr() = mpBegin + n;
		}
	}

	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::shrink_to_fit()
	{
		if (mpEnd == internalCapacityPtr()) // Nothing to do: we are already tight.
			return;

		// This is the simplest way to accomplish this, and it is as efficient as any other.
		this_type temp =
		    this_type(move_iterator<iterator>(begin()), move_iterator<iterator>(end()), internalAllocator());

		// Call DoSwap() rather than swap() as we know our allocators match and we don't want to invoke the code path
		// handling non matching allocators as it imposes additional restrictions on the type of T to be copyable
		DoSwap(temp);
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::pointer vector<T, Allocator>::data() EA_NOEXCEPT
	{
		return mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_pointer vector<T, Allocator>::data() const EA_NOEXCEPT
	{
		return mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reference vector<T, Allocator>::operator[](size_type n)
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			EASTL_FAIL_MSG("vector::operator[] -- out of range");
#elif EASTL_ASSERT_ENABLED
		// We allow the user to use a reference to v[0] of an empty container. But this was merely grandfathered in and
		// ideally we shouldn't allow such access to [0].
		if (EASTL_UNLIKELY((n != 0) && (n >= (static_cast<size_type>(mpEnd - mpBegin)))))
			EASTL_FAIL_MSG("vector::operator[] -- out of range");
#endif

		return *(mpBegin + n);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reference vector<T, Allocator>::operator[](size_type n) const
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			EASTL_FAIL_MSG("vector::operator[] -- out of range");
#elif EASTL_ASSERT_ENABLED
		// We allow the user to use a reference to v[0] of an empty container. But this was merely grandfathered in and
		// ideally we shouldn't allow such access to [0].
		if (EASTL_UNLIKELY((n != 0) && (n >= (static_cast<size_type>(mpEnd - mpBegin)))))
			EASTL_FAIL_MSG("vector::operator[] -- out of range");
#endif

		return *(mpBegin + n);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reference vector<T, Allocator>::at(size_type n)
	{
		// The difference between at() and operator[] is it signals
		// the requested position is out of range by throwing an
		// out_of_range exception.

#if EASTL_EXCEPTIONS_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			throw std::out_of_range("vector::at -- out of range");
#elif EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			EASTL_FAIL_MSG("vector::at -- out of range");
#endif

		return *(mpBegin + n);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reference vector<T, Allocator>::at(size_type n) const
	{
#if EASTL_EXCEPTIONS_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			throw std::out_of_range("vector::at -- out of range");
#elif EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY(n >= (static_cast<size_type>(mpEnd - mpBegin))))
			EASTL_FAIL_MSG("vector::at -- out of range");
#endif

		return *(mpBegin + n);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reference vector<T, Allocator>::front()
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY((mpBegin == nullptr) ||
		                   (mpEnd <= mpBegin))) // We don't allow the user to reference an empty container.
			EASTL_FAIL_MSG("vector::front -- empty vector");
#else
		// We allow the user to reference an empty container.
#endif

		return *mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reference vector<T, Allocator>::front() const
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY((mpBegin == nullptr) ||
		                   (mpEnd <= mpBegin))) // We don't allow the user to reference an empty container.
			EASTL_FAIL_MSG("vector::front -- empty vector");
#else
		// We allow the user to reference an empty container.
#endif

		return *mpBegin;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reference vector<T, Allocator>::back()
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY((mpBegin == nullptr) ||
		                   (mpEnd <= mpBegin))) // We don't allow the user to reference an empty container.
			EASTL_FAIL_MSG("vector::back -- empty vector");
#else
		// We allow the user to reference an empty container.
#endif

		return *(mpEnd - 1);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::const_reference vector<T, Allocator>::back() const
	{
#if EASTL_ASSERT_ENABLED && EASTL_EMPTY_REFERENCE_ASSERT_ENABLED
		if (EASTL_UNLIKELY((mpBegin == nullptr) ||
		                   (mpEnd <= mpBegin))) // We don't allow the user to reference an empty container.
			EASTL_FAIL_MSG("vector::back -- empty vector");
#else
		// We allow the user to reference an empty container.
#endif

		return *(mpEnd - 1);
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::push_back(const value_type& value)
	{
		if (mpEnd < internalCapacityPtr())
		{
			// Construct first, advance the end only afterwards: this used to be `mpEnd++` inside the
			// placement new, so a throwing copy constructor left the size incremented and an
			// unconstructed slot inside the container (a "phantom" element). DoInsertValueEnd() below
			// already gives this guarantee, and the hashtable/priority_queue callers rely on it.
			::new ((void*)mpEnd) value_type(value);
			++mpEnd;
		}
		else
			DoInsertValueEnd(value);
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::push_back(value_type&& value)
	{
		if (mpEnd < internalCapacityPtr())
		{
			::new ((void*)mpEnd) value_type(eastl::move(value)); // see push_back(const value_type&)
			++mpEnd;
		}
		else
			DoInsertValueEnd(eastl::move(value));
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reference vector<T, Allocator>::push_back()
	{
		if (mpEnd < internalCapacityPtr())
		{
			::new ((void*)mpEnd) value_type(); // see push_back(const value_type&)
			++mpEnd;
		}
		else // Note that in this case we create a temporary, which is less desirable.
			DoInsertValueEnd(value_type());

		return *(mpEnd - 1); // Same as return back();
	}


	template <typename T, typename Allocator>
	inline void* vector<T, Allocator>::push_back_uninitialized()
	{
		if (mpEnd == internalCapacityPtr())
		{
			// Grow geometrically (same policy as the other growth paths); asking for exactly
			// size + 1 here would make repeated calls O(N^2). DoGetNewSize also rejects a full
			// vector at max_size(): GetNewCapacity() alone saturates there, DoGrow() would then
			// find n <= capacity and not reallocate, and the mpEnd++ below would write past the end.
			DoGrow(DoGetNewSize(size_type(mpEnd - mpBegin), 1));
		}

		return mpEnd++;
	}
	template <typename T, typename Allocator>
	inline void* vector<T, Allocator>::push_back_uninitialized(size_t n)
	{
		if (n > size_type(internalCapacityPtr() - mpEnd))
		{
			const size_type nPrevSize = size_type(mpEnd - mpBegin);
			const size_type nNewSize = DoGetNewSize(nPrevSize, n);
			pointer const pNewData = DoAllocate(nNewSize);

#if EASTL_EXCEPTIONS_ENABLED
			pointer pNewEnd = pNewData; // Assign pNewEnd a value here in case the copy throws.
			try
			{
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
			}
			catch (...)
			{
				eastl::destruct(pNewData, pNewEnd);
				DoFree(pNewData, nNewSize);
				throw;
			}
#else
			pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
#endif

			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = pNewEnd;
			internalCapacityPtr() = pNewData + nNewSize;
		}
		auto ptr = mpEnd;
		mpEnd += n;
		return ptr;
	}
	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::resize_uninitialized(size_type n)
	{
		DoValidateSize(n); // 'n' is the target size; n - size() could be representable where n is not
		if (n > (size_type)(mpEnd - mpBegin)) // We expect that more often than not, resizes will be upsizes.
			push_back_uninitialized(n - ((size_type)(mpEnd - mpBegin)));
		else
		{
			eastl::destruct(mpBegin + n, mpEnd);
			mpEnd = mpBegin + n;
		}
	}



	template <typename T, typename Allocator>
	void vector<T, Allocator>::pop_back()
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY(mpEnd <= mpBegin))
			EASTL_FAIL_MSG("vector::pop_back -- empty vector");
#endif
		--mpEnd;
		mpEnd->~value_type();
	}


	template <typename T, typename Allocator>
	template <class... Args>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::emplace(const_iterator position,
	                                                                             Args&&... args)
	{
		const ptrdiff_t n = position - mpBegin; // Save this because we might reallocate.

		if ((mpEnd == internalCapacityPtr()) || (position != mpEnd))
			DoInsertValue(position, eastl::forward<Args>(args)...);
		else
		{
			::new ((void*)mpEnd) value_type(eastl::forward<Args>(args)...);
			++mpEnd; // Increment this after the construction above in case the construction throws an exception.
		}

		return mpBegin + n;
	}

	template <typename T, typename Allocator>
	template <class... Args>
	requires(is_constructible_v<T, Args&&...>) inline
	    typename vector<T, Allocator>::reference vector<T, Allocator>::emplace_back(Args&&... args)
	{
		if (mpEnd < internalCapacityPtr())
		{
			::new ((void*)mpEnd)
			    value_type(eastl::forward<Args>(args)...); // If value_type has a move constructor, it will use it and
			                                               // this operation may be faster than otherwise.
			++mpEnd; // Increment this after the construction above in case the construction throws an exception.
		}
		else
			DoInsertValueEnd(eastl::forward<Args>(args)...);

		return back();
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::insert(const_iterator position,
	                                                                            const value_type& value)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position > mpEnd)))
			EASTL_FAIL_MSG("vector::insert -- invalid position");
#endif

		// We implment a quick pathway for the case that the insertion position is at the end and we have free capacity
		// for it.
		const ptrdiff_t n = position - mpBegin; // Save this because we might reallocate.

		if ((mpEnd == internalCapacityPtr()) || (position != mpEnd))
			DoInsertValue(position, value);
		else
		{
			::new ((void*)mpEnd) value_type(value);
			++mpEnd; // Increment this after the construction above in case the construction throws an exception.
		}

		return mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::insert(const_iterator position,
	                                                                            value_type&& value)
	{
		return emplace(position, eastl::move(value));
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::insert(const_iterator position,
	                                                                            size_type n,
	                                                                            const value_type& value)
	{
		const ptrdiff_t p = position - mpBegin; // Save this because we might reallocate.
		DoInsertValues(position, n, value);
		return mpBegin + p;
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::insert(const_iterator position,
	                                                                            InputIterator first,
	                                                                            InputIterator last)
	{
		const ptrdiff_t n = position - mpBegin; // Save this because we might reallocate.
		DoInsert(position, first, last, is_integral<InputIterator>());
		return mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::insert(const_iterator position,
	                                                                            std::initializer_list<value_type> ilist)
	{
		const ptrdiff_t n = position - mpBegin; // Save this because we might reallocate.
		DoInsert(position, ilist.begin(), ilist.end(), false_type());
		return mpBegin + n;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::erase(const_iterator position)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position >= mpEnd)))
			EASTL_FAIL_MSG("vector::erase -- invalid position");
#endif

		// C++11 stipulates that position is const_iterator, but the return value is iterator.
		iterator destPosition = const_cast<value_type*>(position);

		if ((position + 1) < mpEnd)
			eastl::move(destPosition + 1, mpEnd, destPosition);
		--mpEnd;
		mpEnd->~value_type();
		return destPosition;
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::erase(const_iterator first,
	                                                                           const_iterator last)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((first < mpBegin) || (first > mpEnd) || (last < mpBegin) || (last > mpEnd) ||
		                   (last < first)))
			EASTL_FAIL_MSG("vector::erase -- invalid position");
#endif

		if (first != last)
		{
			iterator const position = const_cast<value_type*>(eastl::move(
			    const_cast<value_type*>(last), const_cast<value_type*>(mpEnd), const_cast<value_type*>(first)));
			eastl::destruct(position, mpEnd);
			mpEnd -= (last - first);
		}

		return const_cast<value_type*>(first);
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::erase_unsorted(const_iterator position)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position >= mpEnd)))
			EASTL_FAIL_MSG("vector::erase -- invalid position");
#endif

		// C++11 stipulates that position is const_iterator, but the return value is iterator.
		iterator destPosition = const_cast<value_type*>(position);
		// Erasing the last element must not move-assign it onto itself: a move assignment that
		// releases the source's resource (unique_ptr, string, or any "steal" implementation) would
		// be reading the value it just destroyed, and the object is destroyed right below anyway.
		if(destPosition != (mpEnd - 1))
			*destPosition = eastl::move(*(mpEnd - 1));

		// pop_back();
		--mpEnd;
		mpEnd->~value_type();

		return destPosition;
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::erase_first(const T& value)
	{
		static_assert(eastl::has_equality_v<T>, "T must be comparable");

		iterator it = eastl::find(begin(), end(), value);

		if (it != end())
			return erase(it);
		else
			return it;
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::iterator vector<T, Allocator>::erase_first_unsorted(const T& value)
	{
		static_assert(eastl::has_equality_v<T>, "T must be comparable");

		iterator it = eastl::find(begin(), end(), value);

		if (it != end())
			return erase_unsorted(it);
		else
			return it;
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::erase_last(const T& value)
	{
		static_assert(eastl::has_equality_v<T>, "T must be comparable");

		reverse_iterator it = eastl::find(rbegin(), rend(), value);

		if (it != rend())
			return erase(it);
		else
			return it;
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::erase_last_unsorted(const T& value)
	{
		static_assert(eastl::has_equality_v<T>, "T must be comparable");

		reverse_iterator it = eastl::find(rbegin(), rend(), value);

		if (it != rend())
			return erase_unsorted(it);
		else
			return it;
	}

	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::erase(const_reverse_iterator position)
	{
		return reverse_iterator(erase((++position).base()));
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::erase(const_reverse_iterator first,
	                                                                                   const_reverse_iterator last)
	{
		// Version which erases in order from first to last.
		// difference_type i(first.base() - last.base());
		// while(i--)
		//     first = erase(first);
		// return first;

		// Version which erases in order from last to first, but is slightly more efficient:
		return reverse_iterator(erase(last.base(), first.base()));
	}


	template <typename T, typename Allocator>
	inline typename vector<T, Allocator>::reverse_iterator vector<T, Allocator>::erase_unsorted(
	    const_reverse_iterator position)
	{
		return reverse_iterator(erase_unsorted((++position).base()));
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::clear() EA_NOEXCEPT
	{
		eastl::destruct(mpBegin, mpEnd);
		mpEnd = mpBegin;
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::reset_lose_memory() EA_NOEXCEPT
	{
		// The reset function is a special extension function which unilaterally
		// resets the container to an empty state without freeing the memory of
		// the contained objects. This is useful for very quickly tearing down a
		// container built into scratch memory.
		mpBegin = mpEnd = internalCapacityPtr() = NULL;
	}


	// swap exchanges the contents of two containers. With respect to the containers allocators,
	// the C11++ Standard (23.2.1/7) states that the behavior of a call to a container's swap function
	// is undefined unless the objects being swapped have allocators that compare equal or
	// allocator_traits<allocator_type>::propagate_on_container_swap::value is true (propagate_on_container_swap
	// is false by default). EASTL doesn't have allocator_traits and so this doesn't directly apply,
	// but EASTL has the effective behavior of propagate_on_container_swap = false for all allocators.
	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::swap(this_type& x) EA_NOEXCEPT
	{
#if defined(EASTL_VECTOR_LEGACY_SWAP_BEHAVIOUR_REQUIRES_COPY_CTOR) && \
    EASTL_VECTOR_LEGACY_SWAP_BEHAVIOUR_REQUIRES_COPY_CTOR
		if (internalAllocator() == x.internalAllocator()) // If allocators are equivalent...
			DoSwap(x);
		else // else swap the contents.
		{
			const this_type temp(*this); // Can't call eastl::swap because that would
			*this = x;                   // itself call this member swap function.
			x = temp;
		}
#else
		// NOTE(rparolin): The previous implementation required T to be copy-constructible in the fall-back case where
		// allocators with unique instances copied elements.  This was an unnecessary restriction and prevented the
		// common usage of vector with non-copyable types (eg. eastl::vector<non_copyable> or
		// eastl::vector<unique_ptr>).
		//
		// The previous implementation violated the following requirements of vector::swap so the fall-back code has
		// been removed.  EASTL implicitly defines 'propagate_on_container_swap = false' therefore the fall-back case is
		// undefined behaviour.  We simply swap the contents and the allocator as that is the common expectation of
		// users and does not put the container into an invalid state since it can not free its memory via its current
		// allocator instance.
		//
		// http://en.cppreference.com/w/cpp/container/vector/swap
		// "Exchanges the contents of the container with those of other. Does not invoke any move, copy, or swap
		// operations on individual elements."
		//
		// http://en.cppreference.com/w/cpp/concept/AllocatorAwareContainer
		// "Swapping two containers with unequal allocators if propagate_on_container_swap is false is undefined
		// behavior."

		DoSwap(x);
#endif
	}


	template <typename T, typename Allocator>
	template <typename ForwardIterator>
	inline typename vector<T, Allocator>::pointer vector<T, Allocator>::DoRealloc(size_type n,
	                                                                              ForwardIterator first,
	                                                                              ForwardIterator last,
	                                                                              should_copy_tag)
	{
		T* const p = DoAllocate(n);                    // p is of type T* but is not constructed.
		eastl::uninitialized_copy_ptr(first, last, p); // copy-constructs p from [first,last).
		return p;
	}


	template <typename T, typename Allocator>
	template <typename ForwardIterator>
	inline typename vector<T, Allocator>::pointer vector<T, Allocator>::DoRealloc(size_type n,
	                                                                              ForwardIterator first,
	                                                                              ForwardIterator last,
	                                                                              should_move_tag)
	{
		T* const p = DoAllocate(n);                                // p is of type T* but is not constructed.
		eastl::uninitialized_move_ptr_if_noexcept(first, last, p); // move-constructs p from [first,last).
		return p;
	}


	template <typename T, typename Allocator>
	template <typename Integer>
	inline void vector<T, Allocator>::DoInit(Integer n, Integer value, true_type)
	{
		mpBegin = DoAllocate((size_type)n);
		internalCapacityPtr() = mpBegin + n;
		mpEnd = internalCapacityPtr();

		typedef typename eastl::remove_const<T>::type
		    non_const_value_type; // If T is a const type (e.g. const int) then we need to initialize it as if it were
		                          // non-const.
		eastl::uninitialized_fill_n_ptr<value_type, Integer>((non_const_value_type*)mpBegin, n, value);
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline void vector<T, Allocator>::DoInit(InputIterator first, InputIterator last, false_type)
	{
		typedef typename eastl::iterator_traits<InputIterator>::iterator_category IC;
		DoInitFromIterator(first, last, IC());
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline void vector<T, Allocator>::DoInitFromIterator(InputIterator first,
	                                                     InputIterator last,
	                                                     EASTL_ITC_NS::input_iterator_tag)
	{
		// To do: Use emplace_back instead of push_back(). Our emplace_back will work below without any ifdefs.
		for (; first != last;
		     ++first)          // InputIterators by definition actually only allow you to iterate through them once.
			push_back(*first); // Thus the standard *requires* that we do this (inefficient) implementation.
	} // Luckily, InputIterators are in practice almost never used, so this code will likely never get executed.


	template <typename T, typename Allocator>
	template <typename ForwardIterator>
	inline void vector<T, Allocator>::DoInitFromIterator(ForwardIterator first,
	                                                     ForwardIterator last,
	                                                     EASTL_ITC_NS::forward_iterator_tag)
	{
		const size_type n = (size_type)eastl::distance(first, last);
		mpBegin = DoAllocate(n);
		internalCapacityPtr() = mpBegin + n;
		mpEnd = internalCapacityPtr();

		typedef typename eastl::remove_const<T>::type
		    non_const_value_type; // If T is a const type (e.g. const int) then we need to initialize it as if it were
		                          // non-const.
		eastl::uninitialized_copy_ptr(first, last, (non_const_value_type*)mpBegin);
	}


	template <typename T, typename Allocator>
	template <typename Integer, bool bMove>
	inline void vector<T, Allocator>::DoAssign(Integer n, Integer value, true_type)
	{
		DoAssignValues(static_cast<size_type>(n), static_cast<value_type>(value));
	}


	template <typename T, typename Allocator>
	template <typename InputIterator, bool bMove>
	inline void vector<T, Allocator>::DoAssign(InputIterator first, InputIterator last, false_type)
	{
		typedef typename eastl::iterator_traits<InputIterator>::iterator_category IC;
		DoAssignFromIterator<InputIterator, bMove>(first, last, IC());
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoAssignValues(size_type n, const value_type& value)
	{
		if (n > size_type(internalCapacityPtr() - mpBegin)) // If n > capacity ...
		{
			this_type temp(n, value, internalAllocator()); // We have little choice but to reallocate with new memory.
			swap(temp);
		}
		else if (n > size_type(mpEnd - mpBegin)) // If n > size ...
		{
			eastl::fill(mpBegin, mpEnd, value);
			eastl::uninitialized_fill_n_ptr(mpEnd, n - size_type(mpEnd - mpBegin), value);
			mpEnd += n - size_type(mpEnd - mpBegin);
		}
		else // else 0 <= n <= size
		{
			eastl::fill_n(mpBegin, n, value);
			erase(mpBegin + n, mpEnd);
		}
	}


	template <typename T, typename Allocator>
	template <typename InputIterator, bool bMove>
	void vector<T, Allocator>::DoAssignFromIterator(InputIterator first,
	                                                InputIterator last,
	                                                EASTL_ITC_NS::input_iterator_tag)
	{
		iterator position(mpBegin);

		while ((position != mpEnd) && (first != last))
		{
			*position = *first;
			++first;
			++position;
		}
		if (first == last)
			erase(position, mpEnd);
		else
			insert(mpEnd, first, last);
	}


	template <typename T, typename Allocator>
	template <typename RandomAccessIterator, bool bMove>
	void vector<T, Allocator>::DoAssignFromIterator(RandomAccessIterator first,
	                                                RandomAccessIterator last,
	                                                EASTL_ITC_NS::random_access_iterator_tag)
	{
		const size_type n = (size_type)eastl::distance(first, last);

		if (n > size_type(internalCapacityPtr() - mpBegin)) // If n > capacity ...
		{
			pointer const pNewData = DoRealloc(n, first, last, should_move_or_copy_tag<bMove>());
			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = mpBegin + n;
			internalCapacityPtr() = mpEnd;
		}
		else if (n <= size_type(mpEnd - mpBegin)) // If n <= size ...
		{
			pointer const pNewEnd = eastl::copy(
			    first, last, mpBegin); // Since we are copying to mpBegin, we don't have to worry about needing
			                           // copy_backward or a memmove-like copy (as opposed to memcpy-like copy).
			eastl::destruct(pNewEnd, mpEnd);
			mpEnd = pNewEnd;
		}
		else // else size < n <= capacity
		{
			RandomAccessIterator position = first + (mpEnd - mpBegin);
			eastl::copy(first, position,
			            mpBegin); // Since we are copying to mpBegin, we don't have to worry about needing copy_backward
			                      // or a memmove-like copy (as opposed to memcpy-like copy).
			mpEnd = eastl::uninitialized_copy_ptr(position, last, mpEnd);
		}
	}


	template <typename T, typename Allocator>
	template <typename Integer>
	inline void vector<T, Allocator>::DoInsert(const_iterator position, Integer n, Integer value, true_type)
	{
		DoInsertValues(position, static_cast<size_type>(n), static_cast<value_type>(value));
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline void vector<T, Allocator>::DoInsert(const_iterator position,
	                                           InputIterator first,
	                                           InputIterator last,
	                                           false_type)
	{
		typedef typename eastl::iterator_traits<InputIterator>::iterator_category IC;
		DoInsertFromIterator(position, first, last, IC());
	}


	template <typename T, typename Allocator>
	template <typename InputIterator>
	inline void vector<T, Allocator>::DoInsertFromIterator(const_iterator position,
	                                                       InputIterator first,
	                                                       InputIterator last,
	                                                       EASTL_ITC_NS::input_iterator_tag)
	{
		for (; first != last; ++first, ++position)
			position = insert(position, *first);
	}


	template <typename T, typename Allocator>
	template <typename BidirectionalIterator>
	void vector<T, Allocator>::DoInsertFromIterator(const_iterator position,
	                                                BidirectionalIterator first,
	                                                BidirectionalIterator last,
	                                                EASTL_ITC_NS::bidirectional_iterator_tag)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position > mpEnd)))
			EASTL_FAIL_MSG("vector::insert -- invalid position");
#endif

		// C++11 stipulates that position is const_iterator, but the return value is iterator.
		iterator destPosition = const_cast<value_type*>(position);

		if (first != last)
		{
			const size_type n =
			    (size_type)eastl::distance(first, last); // n is the number of elements we are inserting.

			if (n <= size_type(internalCapacityPtr() - mpEnd)) // If n fits within the existing capacity...
			{
				const size_type nExtra = static_cast<size_type>(mpEnd - destPosition);

				if (n <
				    nExtra) // If the inserted values are entirely within initialized memory (i.e. are before mpEnd)...
				{
					eastl::uninitialized_move_ptr(mpEnd - n, mpEnd, mpEnd);
					eastl::move_backward(destPosition, mpEnd - n,
					                     mpEnd); // We need move_backward because of potential overlap issues.
					eastl::copy(first, last, destPosition);
				}
				else
				{
					BidirectionalIterator iTemp = first;
					eastl::advance(iTemp, nExtra);
					eastl::uninitialized_copy_ptr(iTemp, last, mpEnd);
					eastl::uninitialized_move_ptr(destPosition, mpEnd, mpEnd + n - nExtra);
					eastl::copy_backward(first, iTemp, destPosition + nExtra);
				}

				mpEnd += n;
			}
			else // else we need to expand our capacity.
			{
				const size_type nPrevSize = size_type(mpEnd - mpBegin);
				const size_type nNewSize = DoGetNewSize(nPrevSize, n);
				pointer const pNewData = DoAllocate(nNewSize);

#if EASTL_EXCEPTIONS_ENABLED
				pointer pNewEnd = pNewData;
				try
				{
					pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, destPosition, pNewData);
					pNewEnd = eastl::uninitialized_copy_ptr(first, last, pNewEnd);
					pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(destPosition, mpEnd, pNewEnd);
				}
				catch (...)
				{
					eastl::destruct(pNewData, pNewEnd);
					DoFree(pNewData, nNewSize);
					throw;
				}
#else
				pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, destPosition, pNewData);
				pNewEnd = eastl::uninitialized_copy_ptr(first, last, pNewEnd);
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(destPosition, mpEnd, pNewEnd);
#endif

				eastl::destruct(mpBegin, mpEnd);
				DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

				mpBegin = pNewData;
				mpEnd = pNewEnd;
				internalCapacityPtr() = pNewData + nNewSize;
			}
		}
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoInsertValues(const_iterator position, size_type n, const value_type& value)
	{
#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position > mpEnd)))
			EASTL_FAIL_MSG("vector::insert -- invalid position");
#endif

		// C++11 stipulates that position is const_iterator, but the return value is iterator.
		iterator destPosition = const_cast<value_type*>(position);

		if (n <= size_type(internalCapacityPtr() - mpEnd)) // If n is <= capacity...
		{
			if (n > 0) // To do: See if there is a way we can eliminate this 'if' statement.
			{
				// To consider: Make this algorithm work more like DoInsertValue whereby a pointer to value is used.
				const value_type temp = value;
				const size_type nExtra = static_cast<size_type>(mpEnd - destPosition);

				if (n < nExtra)
				{
					eastl::uninitialized_move_ptr(mpEnd - n, mpEnd, mpEnd);
					eastl::move_backward(destPosition, mpEnd - n,
					                     mpEnd); // We need move_backward because of potential overlap issues.
					eastl::fill(destPosition, destPosition + n, temp);
				}
				else
				{
					eastl::uninitialized_fill_n_ptr(mpEnd, n - nExtra, temp);
					eastl::uninitialized_move_ptr(destPosition, mpEnd, mpEnd + n - nExtra);
					eastl::fill(destPosition, mpEnd, temp);
				}

				mpEnd += n;
			}
		}
		else // else n > capacity
		{
			// Note: the inserted values are constructed before the existing elements are moved out
			// of the old buffer. 'value' may be a reference to an element of this vector (e.g.
			// v.insert(v.begin() + 1, 3, v[0])), and moving [mpBegin, destPosition) first would
			// leave 'value' referring to a moved-from object.
			const size_type nPrevSize = size_type(mpEnd - mpBegin);
			const size_type nPos      = size_type(destPosition - mpBegin);
			const size_type nNewSize = DoGetNewSize(nPrevSize, n);
			pointer const pNewData   = DoAllocate(nNewSize);
			pointer const pNewValues = pNewData + nPos;

#if EASTL_EXCEPTIONS_ENABLED
			pointer pNewFillEnd = pNewValues;
			pointer pNewEnd     = pNewData;
			try
			{
				for (; pNewFillEnd != pNewValues + n; ++pNewFillEnd) // one at a time, so that a throw can be cleaned up
					::new ((void*)pNewFillEnd) value_type(value);
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, destPosition, pNewData);
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(destPosition, mpEnd, pNewEnd + n);
			}
			catch (...)
			{
				eastl::destruct(pNewData, pNewEnd);
				eastl::destruct(pNewValues, pNewFillEnd);
				DoFree(pNewData, nNewSize);
				throw;
			}
#else
			for (pointer pNewFillEnd = pNewValues, pNewValuesEnd = pNewValues + n; pNewFillEnd != pNewValuesEnd; ++pNewFillEnd)
				::new ((void*)pNewFillEnd) value_type(value);
			pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, destPosition, pNewData);
			pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(destPosition, mpEnd, pNewEnd + n);
#endif

			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = pNewEnd;
			internalCapacityPtr() = pNewData + nNewSize;
		}
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoClearCapacity() // This function exists because set_capacity() currently indirectly
	                                             // requires value_type to be default-constructible,
	{ // and some functions that need to clear our capacity (e.g. operator=) aren't supposed to require
	  // default-constructibility.
		clear();
		// Note: this must actually release the buffer. A previous implementation moved *this into a
		// temporary and swapped it back, which left the buffer (and its allocator association) intact.
		DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));
		mpBegin = mpEnd = internalCapacityPtr() = nullptr;
	}


	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoGrow(size_type n)
	{
		pointer const pNewData = DoAllocate(n);

		// Moving the existing elements can throw (value_type has a throwing move ctor and no copy
		// ctor). *this is fully constructed, so the old buffer stays owned by it, but nothing else
		// refers to the new buffer: without the handler below it would leak.
#if EASTL_EXCEPTIONS_ENABLED
		pointer pNewEnd = pNewData;
		try
		{
			pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
		}
		catch (...)
		{
			eastl::destruct(pNewData, pNewEnd);
			DoFree(pNewData, n);
			throw;
		}
#else
		pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
#endif

		eastl::destruct(mpBegin, mpEnd);
		DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

		mpBegin = pNewData;
		mpEnd = pNewEnd;
		internalCapacityPtr() = pNewData + n;
	}


	template <typename T, typename Allocator>
	inline void vector<T, Allocator>::DoSwap(this_type& x)
	{
		eastl::swap(mpBegin, x.mpBegin);
		eastl::swap(mpEnd, x.mpEnd);
		eastl::swap(mCapacityAllocator, x.mCapacityAllocator); // We do this even if EASTL_ALLOCATOR_COPY_ENABLED is 0.
	}

	// The code duplication between this and the version that takes no value argument and default constructs the values
	// is unfortunate but not easily resolved without relying on C++11 perfect forwarding.
	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoInsertValuesEnd(size_type n, const value_type& value)
	{
		if (n > size_type(internalCapacityPtr() - mpEnd))
		{
			// Note: the n appended elements are constructed before the existing ones are moved out
			// of the old buffer. 'value' may be a reference to an element of this vector (e.g.
			// v.resize(v.size() + 1, v[0])), and moving [mpBegin, mpEnd) first would leave 'value'
			// referring to a moved-from object.
			const size_type nPrevSize = size_type(mpEnd - mpBegin);
			const size_type nNewSize = DoGetNewSize(nPrevSize, n);
			pointer const pNewData   = DoAllocate(nNewSize);
			pointer const pNewValues = pNewData + nPrevSize;

#if EASTL_EXCEPTIONS_ENABLED
			pointer pNewFillEnd = pNewValues;
			pointer pNewEnd     = pNewData;
			try
			{
				for (; pNewFillEnd != pNewValues + n; ++pNewFillEnd) // one at a time, so that a throw can be cleaned up
					::new ((void*)pNewFillEnd) value_type(value);
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
			}
			catch (...)
			{
				eastl::destruct(pNewData, pNewEnd);
				eastl::destruct(pNewValues, pNewFillEnd);
				DoFree(pNewData, nNewSize);
				throw;
			}
#else
			for (pointer pNewFillEnd = pNewValues, pNewValuesEnd = pNewValues + n; pNewFillEnd != pNewValuesEnd; ++pNewFillEnd)
				::new ((void*)pNewFillEnd) value_type(value);
			pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
#endif

			pNewEnd += n;

			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = pNewEnd;
			internalCapacityPtr() = pNewData + nNewSize;
		}
		else
		{
			eastl::uninitialized_fill_n_ptr(mpEnd, n, value);
			mpEnd += n;
		}
	}

	template <typename T, typename Allocator>
	void vector<T, Allocator>::DoInsertValuesEnd(size_type n)
	{
		if (n > size_type(internalCapacityPtr() - mpEnd))
		{
			const size_type nPrevSize = size_type(mpEnd - mpBegin);
			const size_type nNewSize = DoGetNewSize(nPrevSize, n);
			pointer const pNewData = DoAllocate(nNewSize);

#if EASTL_EXCEPTIONS_ENABLED
			pointer pNewEnd = pNewData; // Assign pNewEnd a value here in case the copy throws.
			try
			{
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
				// The default construction of the n appended elements can throw too, and it has to run
				// inside this handler: it used to sit after it, so a throwing default ctor leaked the new
				// buffer. The helper destroys the elements it already constructed before rethrowing, so
				// the handler below only has to destroy the moved range.
				eastl::uninitialized_default_fill_n(pNewEnd, n);
			}
			catch (...)
			{
				eastl::destruct(pNewData, pNewEnd);
				DoFree(pNewData, nNewSize);
				throw;
			}
#else
			pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
			eastl::uninitialized_default_fill_n(pNewEnd, n);
#endif

			pNewEnd += n;

			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = pNewEnd;
			internalCapacityPtr() = pNewData + nNewSize;
		}
		else
		{
			eastl::uninitialized_default_fill_n(mpEnd, n);
			mpEnd += n;
		}
	}

	template <typename T, typename Allocator>
	template <typename... Args>
	void vector<T, Allocator>::DoInsertValue(const_iterator position, Args&&... args)
	{
		// To consider: It's feasible that the args is from a value_type comes from within the current sequence itself
		// and so we need to be sure to handle that case. This is different from insert(position, const value_type&)
		// because in this case value is potentially being modified.

#if EASTL_ASSERT_ENABLED
		if (EASTL_UNLIKELY((position < mpBegin) || (position > mpEnd)))
			EASTL_FAIL_MSG("vector::insert/emplace -- invalid position");
#endif

		// C++11 stipulates that position is const_iterator, but the return value is iterator.
		iterator destPosition = const_cast<value_type*>(position);

		if (mpEnd != internalCapacityPtr()) // If size < capacity ...
		{
			// We need to take into account the possibility that args is a value_type that comes from within the vector
			// itself. creating a temporary value on the stack here is not an optimal way to solve this because
			// sizeof(value_type) may be too much for the given platform. An alternative solution may be to specialize
			// this function for the case of the argument being const value_type& or value_type&&.
			EASTL_ASSERT(position <
			             mpEnd); // While insert at end() is valid, our design is such that calling code should handle
			                     // that case before getting here, as our streamlined logic directly doesn't handle this
			                     // particular case due to resulting negative ranges.
#if EASTL_USE_FORWARD_WORKAROUND
			auto value =
			    value_type(eastl::forward<Args>(args)...); // Workaround for compiler bug in VS2013 which results in a
			                                               // compiler internal crash while compiling this code.
#else
			value_type value(eastl::forward<Args>(args)...); // Need to do this before the move_backward below because
			                                                 // maybe args refers to something within the moving range.
#endif
			::new (static_cast<void*>(mpEnd)) value_type(
			    eastl::move(*(mpEnd - 1))); // mpEnd is uninitialized memory, so we must construct into it instead of
			                                // move into it like we do with the other elements below.
			eastl::move_backward(destPosition, mpEnd - 1,
			                     mpEnd); // We need to go backward because of potential overlap issues.
			eastl::destruct(destPosition);
			::new (static_cast<void*>(destPosition))
			    value_type(eastl::move(value)); // Move the value argument to the given position.
			++mpEnd;
		}
		else // else (size == capacity)
		{
			const size_type nPosSize = size_type(destPosition - mpBegin); // Index of the insertion position.
			const size_type nPrevSize = size_type(mpEnd - mpBegin);
			const size_type nNewSize = DoGetNewSize(nPrevSize, 1); // rejects nPrevSize + 1 > max_size()
			pointer const pNewData = DoAllocate(nNewSize);

#if EASTL_EXCEPTIONS_ENABLED
			pointer pNewEnd = pNewData;
			try
			{ // To do: We are not handling exceptions properly below.  In particular we don't want to
				// call eastl::destruct on the entire range if only the first part of the range was constructed.
				::new ((void*)(pNewData + nPosSize)) value_type(eastl::forward<Args>(
				    args)...);  // Because the old data is potentially being moved rather than copied, we need to move.
				pNewEnd = NULL; // Set to NULL so that in catch we can tell the exception occurred during the next call.
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(
				    mpBegin, destPosition,
				    pNewData); // the value first, because it might possibly be a reference to the old data being moved.
				pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(destPosition, mpEnd, ++pNewEnd);
			}
			catch (...)
			{
				if (pNewEnd)
					eastl::destruct(pNewData, pNewEnd); // Destroy what has been constructed so far.
				else
					eastl::destruct(pNewData + nPosSize); // The exception occurred during the first uninitialized move,
					                                      // so destroy only the value at nPosSize.
				DoFree(pNewData, nNewSize);
				throw;
			}
#else
			::new ((void*)(pNewData + nPosSize)) value_type(eastl::forward<Args>(
			    args)...); // Because the old data is potentially being moved rather than copied, we need to move
			pointer pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(
			    mpBegin, destPosition,
			    pNewData); // the value first, because it might possibly be a reference to the old data being moved.
			pNewEnd = eastl::uninitialized_move_ptr_if_noexcept(
			    destPosition, mpEnd,
			    ++pNewEnd); // Question: with exceptions disabled, do we assume all operations are noexcept and thus
			                // there's no need for uninitialized_move_ptr_if_noexcept?
#endif

			eastl::destruct(mpBegin, mpEnd);
			DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

			mpBegin = pNewData;
			mpEnd = pNewEnd;
			internalCapacityPtr() = pNewData + nNewSize;
		}
	}


	template <typename T, typename Allocator>
	template <typename... Args>
	void vector<T, Allocator>::DoInsertValueEnd(Args&&... args)
	{
		const size_type nPrevSize = size_type(mpEnd - mpBegin);
		const size_type nNewSize = DoGetNewSize(nPrevSize, 1); // rejects nPrevSize + 1 > max_size()
		pointer const pNewData = DoAllocate(nNewSize);

		// Note: the new element is constructed *before* the existing elements are moved out of the
		// old buffer. Otherwise a self-referencing argument (e.g. v.push_back(v[0])) would be read
		// from an already moved-from element.
		pointer const pNewValue = pNewData + nPrevSize;

#if EASTL_EXCEPTIONS_ENABLED
		pointer pNewEnd = pNewData;
		bool bValueConstructed = false;
		try
		{
			// The appended element is constructed first (see above) and its construction may throw by
			// itself: it has to be inside the handler, otherwise the new buffer would leak.
			::new ((void*)pNewValue) value_type(eastl::forward<Args>(args)...);
			bValueConstructed = true;
			for (pointer p = mpBegin; p != mpEnd; ++p, ++pNewEnd)
				::new ((void*)pNewEnd) value_type(eastl::move_if_noexcept(*p));
		}
		catch (...)
		{
			eastl::destruct(pNewData, pNewEnd);
			if(bValueConstructed) // destroy the appended element only if it was fully constructed
				eastl::destruct(pNewValue, pNewValue + 1);
			DoFree(pNewData, nNewSize);
			throw;
		}
		// The loop above only advances past the *moved* elements; the appended element that was
		// constructed at pNewValue (== pNewData + nPrevSize) is part of the new range as well.
		pNewEnd = pNewValue + 1;
#else
		::new ((void*)pNewValue) value_type(eastl::forward<Args>(args)...);
		eastl::uninitialized_move_ptr_if_noexcept(mpBegin, mpEnd, pNewData);
		pointer pNewEnd = pNewValue + 1;
#endif

		eastl::destruct(mpBegin, mpEnd);
		DoFree(mpBegin, (size_type)(internalCapacityPtr() - mpBegin));

		mpBegin = pNewData;
		mpEnd = pNewEnd;
		internalCapacityPtr() = pNewData + nNewSize;
	}


	template <typename T, typename Allocator>
	inline bool vector<T, Allocator>::validate() const EA_NOEXCEPT
	{
		if (mpEnd < mpBegin)
			return false;
		if (internalCapacityPtr() < mpEnd)
			return false;
		return true;
	}


	template <typename T, typename Allocator>
	inline int vector<T, Allocator>::validate_iterator(const_iterator i) const EA_NOEXCEPT
	{
		if (i >= mpBegin)
		{
			if (i < mpEnd)
				return (isf_valid | isf_current | isf_can_dereference);

			if (i <= mpEnd)
				return (isf_valid | isf_current);
		}

		return isf_none;
	}


	///////////////////////////////////////////////////////////////////////
	// global operators
	///////////////////////////////////////////////////////////////////////

	template <typename T, typename Allocator>
	inline bool operator==(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return ((a.size() == b.size()) && eastl::equal(a.begin(), a.end(), b.begin()));
	}

#if defined(EA_COMPILER_HAS_THREE_WAY_COMPARISON)
	template <typename T, typename Allocator>
	inline synth_three_way_result<T> operator<=>(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return eastl::lexicographical_compare_three_way(a.begin(), a.end(), b.begin(), b.end(), synth_three_way{});
	}
#else
	template <typename T, typename Allocator>
	inline bool operator!=(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return ((a.size() != b.size()) || !eastl::equal(a.begin(), a.end(), b.begin()));
	}


	template <typename T, typename Allocator>
	inline bool operator<(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return eastl::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
	}


	template <typename T, typename Allocator>
	inline bool operator>(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return b < a;
	}


	template <typename T, typename Allocator>
	inline bool operator<=(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return !(b < a);
	}


	template <typename T, typename Allocator>
	inline bool operator>=(const vector<T, Allocator>& a, const vector<T, Allocator>& b)
	{
		return !(a < b);
	}
#endif

	template <typename T, typename Allocator>
	inline void swap(vector<T, Allocator>& a, vector<T, Allocator>& b) EA_NOEXCEPT_IF(EA_NOEXCEPT_EXPR(a.swap(b)))
	{
		a.swap(b);
	}


	///////////////////////////////////////////////////////////////////////
	// erase / erase_if
	//
	// https://en.cppreference.com/w/cpp/container/vector/erase2
	///////////////////////////////////////////////////////////////////////
	template <class T, class Allocator, class U>
	void erase(vector<T, Allocator>& c, const U& value)
	{
		// Erases all elements that compare equal to value from the container.
		c.erase(eastl::remove(c.begin(), c.end(), value), c.end());
	}

	template <class T, class Allocator, class Predicate>
	void erase_if(vector<T, Allocator>& c, Predicate predicate)
	{
		// Erases all elements that satisfy the predicate pred from the container.
		c.erase(eastl::remove_if(c.begin(), c.end(), predicate), c.end());
	}

	///////////////////////////////////////////////////////////////////////
	// erase_unsorted / erase_unsorted_if
	//
	// Serve a similar purpose as erase/erase_if above, but do not preserve the
	// relative order of what is left in the vector: elements are moved in from
	// the back, which avoids shifting and keeps the operation O(n) with fewer
	// moves.
	///////////////////////////////////////////////////////////////////////
	template <class T, class Allocator, class U>
	typename vector<T, Allocator>::size_type erase_unsorted(vector<T, Allocator>& c, const U& value)
	{
		auto itRemove = c.begin();
		auto ritMove = c.rbegin();

		while(true)
		{
			itRemove = eastl::find(itRemove, ritMove.base(), value);
			if (itRemove == ritMove.base()) // any elements to remove?
				break;

			ritMove = eastl::find_if(ritMove, eastl::make_reverse_iterator(itRemove), [&value](const T& elem) { return elem != value; });
			if (itRemove == ritMove.base()) // any elements that can be moved into place?
				break;

			*itRemove = eastl::move(*ritMove);
			++itRemove;
			++ritMove;
		}

		// now all elements in the range [itRemove, c.end()) are either to be removed or have already been moved from.
		auto numRemoved = eastl::distance(itRemove, c.end());
		eastl::destruct(itRemove, c.end());
		c.mpEnd = itRemove;

		// Note: This is technically a lossy conversion when size_type
		// is 32bits and ptrdiff_t is 64bits (could happen on 64bit
		// systems when EASTL_SIZE_T_32BIT is set). In practice this
		// is fine because if EASTL_SIZE_T_32BIT is set then the vector
		// should not have more elements than fit in a uint32_t and so
		// the distance here should fit in a size_type.
		return static_cast<typename vector<T, Allocator>::size_type>(numRemoved);
	}

	template <class T, class Allocator, class Predicate>
	typename vector<T, Allocator>::size_type erase_unsorted_if(vector<T, Allocator>& c, Predicate predicate)
	{
		// Erases all elements that satisfy predicate from the container.
		auto itRemove = c.begin();
		auto ritMove = c.rbegin();

		while(true)
		{
			itRemove = eastl::find_if(itRemove, ritMove.base(), predicate);
			if (itRemove == ritMove.base()) // any elements to remove?
				break;

			ritMove = eastl::find_if(ritMove, eastl::make_reverse_iterator(itRemove), not_fn(predicate));
			if (itRemove == ritMove.base()) // any elements that can be moved into place?
				break;

			*itRemove = eastl::move(*ritMove);
			++itRemove;
			++ritMove;
		}

		// now all elements in the range [itRemove, c.end()) are either to be removed or have already been moved from.
		auto numRemoved = eastl::distance(itRemove, c.end());
		eastl::destruct(itRemove, c.end());
		c.mpEnd = itRemove;

		return static_cast<typename vector<T, Allocator>::size_type>(numRemoved);
	}
} // namespace eastl


EA_RESTORE_VC_WARNING();
EA_RESTORE_VC_WARNING();


#endif // Header include guard
