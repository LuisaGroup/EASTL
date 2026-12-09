///////////////////////////////////////////////////////////////////////////////
// Copyright (c) Electronic Arts Inc. All rights reserved.
///////////////////////////////////////////////////////////////////////////////

#ifndef EASTL_SEGMENTED_VECTOR_H
#define EASTL_SEGMENTED_VECTOR_H

#if defined(EA_PRAGMA_ONCE_SUPPORTED)
	#pragma once 
#endif

#include <EASTL/allocator.h>   // EASTLAllocatorType, the default Allocator template argument below
#include <EASTL/internal/config.h>
#include <EASTL/type_traits.h> // eastl::remove_const

namespace eastl
{
	template<typename T, size_t Count, typename Allocator = EASTLAllocatorType>
	class segment
	{
	public:
		typedef eastl_size_t					size_type;
		typedef segment<T, Count, Allocator>	this_type;
		typedef T*								iterator;
		typedef const T*						const_iterator;

		const this_type*		next_segment() const;
		this_type*				next_segment();

		const_iterator			begin() const;
		iterator				begin();

		const_iterator			end() const;
		iterator				end();

	private:
		static const uintptr_t	kIsLastSegment = 1 << 0;
		uintptr_t				mPrev;

		union
		{
			this_type*			mNext;
			size_type			mSize;
		};
		T						mData[Count];
		template<typename, size_t, typename> friend class segmented_vector;
		template<typename, size_t, typename> friend struct segmented_vector_iterator;
	};


	template <typename T, size_t Count, typename Allocator = EASTLAllocatorType>
	struct segmented_vector_iterator
	{
	public:
        typedef segmented_vector_iterator<T, Count, Allocator>	this_type;
		// Never const-qualified, even for the const iterator: this is deliberate. The iterator never
		// writes through the segment (only mCurrent/mEnd, which do carry the const qualification, are
		// used for element access), and keeping a single segment instantiation for both iterator
		// flavours is what makes segmented_vector::begin() const cast-free. For the same reason the
		// container itself requires a non-const T (see the static_assert in segmented_vector).
		typedef segment<typename eastl::remove_const<T>::type, Count, Allocator>	segment_type;

        T*						operator->() const;
        T&						operator*() const;

        this_type&				operator++();
        this_type				operator++(int);
		
	public:
		T*						mCurrent;
		T*						mEnd;
		segment_type*			mSegment;
	};


	template <typename T, size_t Count, typename Allocator = EASTLAllocatorType>
	class segmented_vector
	{
	public:
		typedef eastl_size_t												size_type;
		typedef segmented_vector<T, Count, Allocator>						this_type;
		typedef segment<T, Count, Allocator>								segment_type;
        typedef Allocator													allocator_type;
		typedef segmented_vector_iterator<const T, Count, Allocator>		const_iterator;
		typedef segmented_vector_iterator<T, Count, Allocator>				iterator;

		// segmented_vector::segment_type is segment<T, ...> (see the note in segment), i.e. the segment
		// metadata has the same type in the mutable and in the const iterator. That only works because
		// T is a plain value type here; a const container would need a const segment type and a
		// converting iterator to keep element access const-correct. Rejecting it is intentional - use
		// a segmented_vector<remove_const_t<T>> and its const member functions instead.
		static_assert(!eastl::is_const<T>::value,
			"segmented_vector<T> requires a non-const T; use segmented_vector<eastl::remove_const_t<T>> "
			"and its const member functions for const access");


								segmented_vector(const Allocator& allocator = Allocator());
								segmented_vector(const this_type& other);
								segmented_vector(this_type&& other);
		this_type&				operator=(const this_type& other);
		this_type&				operator=(this_type&& other);
								~segmented_vector();

		allocator_type&			get_allocator();

		const segment_type*		first_segment() const;
		segment_type*			first_segment();
		const_iterator			begin() const;
		iterator				begin();

		const_iterator			end() const;
		iterator				end();

		size_type				size() const;
		size_type				segment_count() const;
		T&						front();
		T&						back();

		bool					empty() const;
        void					clear();

		T&						push_back();
		T&						push_back(const T& value);
		void*					push_back_uninitialized();

		void					pop_back();

		void					erase_unsorted(segment_type& segment, typename segment_type::iterator it);
		iterator				erase_unsorted(const iterator& i);

		void					swap(this_type& other);

	protected:
		segment_type*			DoAllocSegment(segment_type* prevSegment);
		void*					DoPushBack();

		allocator_type			mAllocator;
		segment_type*			mFirstSegment;
		segment_type*			mLastSegment;
		size_type				mSegmentCount;
	};


	template<typename T, size_t Count, typename Allocator>
	inline const segment<T, Count, Allocator>*
	segment<T, Count, Allocator>::next_segment() const
	{
		if (mPrev & kIsLastSegment)
			return 0;
		else
			return mNext;
	}

	template<typename T, size_t Count, typename Allocator>
	inline segment<T, Count, Allocator>*
	segment<T, Count, Allocator>::next_segment()
	{
		if (mPrev & kIsLastSegment)
			return 0;
		else
			return mNext;
	}

	template<typename T, size_t Count, typename Allocator>
	inline typename segment<T, Count, Allocator>::const_iterator
	segment<T, Count, Allocator>::begin() const
	{
		return mData;
	}

	template<typename T, size_t Count, typename Allocator>
	inline typename segment<T, Count, Allocator>::iterator
	segment<T, Count, Allocator>::begin()
	{
		return mData;
	}

	template<typename T, size_t Count, typename Allocator>
	inline typename segment<T, Count, Allocator>::const_iterator
	segment<T, Count, Allocator>::end() const
	{
		if (mPrev & kIsLastSegment)
			return mData + mSize;
		else
			return mData + Count;
	}

	template<typename T, size_t Count, typename Allocator>
	inline typename segment<T, Count, Allocator>::iterator
	segment<T, Count, Allocator>::end()
	{
		if (mPrev & kIsLastSegment)
			return mData + mSize;
		else
			return mData + Count;
	}

	template<typename T, size_t Count, typename Allocator>
    T*
	segmented_vector_iterator<T, Count, Allocator>::operator->() const
	{
		return mCurrent;
	}

	template<typename T, size_t Count, typename Allocator>
    T&
	segmented_vector_iterator<T, Count, Allocator>::operator*() const
	{
		return *mCurrent;
	}

	template<typename T, size_t Count, typename Allocator>
    segmented_vector_iterator<T, Count, Allocator>&
	segmented_vector_iterator<T, Count, Allocator>::operator++()
	{
		++mCurrent;
        if(EASTL_UNLIKELY(mCurrent == mEnd))
        {
			if (!(mSegment->mPrev & segment_type::kIsLastSegment))
			{
				mSegment = mSegment->mNext;
				mCurrent = mSegment->begin();
				mEnd = mSegment->end();
			}
			else
				mCurrent = 0;
        }
        return *this;
	}

	template<typename T, size_t Count, typename Allocator>
    segmented_vector_iterator<T, Count, Allocator>
	segmented_vector_iterator<T, Count, Allocator>::operator++(int)
	{
		this_type i(*this);
		operator++();
		return i;
	}


	template <typename T, size_t Count, typename Allocator>
	inline segmented_vector<T, Count, Allocator>::segmented_vector(const Allocator& allocator)
	:	mAllocator(allocator)
	,	mFirstSegment(0)
	,	mLastSegment(0)
	,	mSegmentCount(0)
	{
	}

	template <typename T, size_t Count, typename Allocator>
	inline segmented_vector<T, Count, Allocator>::segmented_vector(const this_type& other)
	:	mAllocator(other.mAllocator)
	,	mFirstSegment(0)
	,	mLastSegment(0)
	,	mSegmentCount(0)
	{
		for(const_iterator i = other.begin(); i != other.end(); ++i)
			push_back(*i);
	}

	template <typename T, size_t Count, typename Allocator>
	inline segmented_vector<T, Count, Allocator>::segmented_vector(this_type&& other)
	:	mAllocator(other.mAllocator)
	,	mFirstSegment(other.mFirstSegment)
	,	mLastSegment(other.mLastSegment)
	,	mSegmentCount(other.mSegmentCount)
	{
		other.mFirstSegment = 0;
		other.mLastSegment  = 0;
		other.mSegmentCount = 0;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::this_type&
	segmented_vector<T, Count, Allocator>::operator=(const this_type& other)
	{
		if(this != &other)
		{
			clear(); // Elements are copy constructed with our own allocator.

			for(const_iterator i = other.begin(); i != other.end(); ++i)
				push_back(*i);
		}
		return *this;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::this_type&
	segmented_vector<T, Count, Allocator>::operator=(this_type&& other)
	{
		if(this != &other)
		{
			clear(); // Release our own segments before adopting someone else's.

			mAllocator    = other.mAllocator; // The adopted segments must be freed with the allocator that made them.
			mFirstSegment = other.mFirstSegment;
			mLastSegment  = other.mLastSegment;
			mSegmentCount = other.mSegmentCount;

			other.mFirstSegment = 0;
			other.mLastSegment  = 0;
			other.mSegmentCount = 0;
		}
		return *this;
	}

	template <typename T, size_t Count, typename Allocator>
	inline segmented_vector<T, Count, Allocator>::~segmented_vector()
	{
		clear();
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::allocator_type&
	segmented_vector<T, Count, Allocator>::get_allocator()
	{
		return mAllocator;
	}

	template <typename T, size_t Count, typename Allocator>
	inline const typename segmented_vector<T, Count, Allocator>::segment_type*
	segmented_vector<T, Count, Allocator>::first_segment() const
	{
		return mFirstSegment;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::segment_type*
	segmented_vector<T, Count, Allocator>::first_segment()
	{
		return mFirstSegment;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::const_iterator
	segmented_vector<T, Count, Allocator>::begin() const
	{
		// No cast is needed: segmented_vector_iterator keeps its segment pointer as
		// segment<remove_const_t<T>, ...>*, also for the const instantiation (only mCurrent/mEnd are
		// const-qualified), so the mutable and the const iterator share one segment type.
		const_iterator i;
		i.mCurrent = mFirstSegment ? mFirstSegment->begin() : nullptr;
		i.mEnd     = mFirstSegment ? mFirstSegment->end() : nullptr;
		i.mSegment = mFirstSegment;
		return i;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::iterator
	segmented_vector<T, Count, Allocator>::begin()
	{
		// All three members are always initialized: an iterator (and especially end()) is compared and
		// copied, and it used to leave mEnd (and, for end(), mEnd/mSegment) uninitialized.
		iterator i;
		i.mSegment = mFirstSegment;
		i.mCurrent = mFirstSegment ? mFirstSegment->begin() : nullptr;
		i.mEnd     = mFirstSegment ? mFirstSegment->end() : nullptr;
		return i;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::const_iterator
	segmented_vector<T, Count, Allocator>::end() const
	{
		const_iterator i;
		i.mCurrent = 0;
		i.mEnd     = 0;
		i.mSegment = 0;
		return i;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::iterator
	segmented_vector<T, Count, Allocator>::end()
	{
		iterator i;
		i.mCurrent = 0;
		i.mEnd = 0;
		i.mSegment = 0;
		return i;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::size_type
	segmented_vector<T, Count, Allocator>::size() const
	{
		if (segment_type* segment = mLastSegment)
			return (mSegmentCount-1)*Count + segment->mSize;
		return 0;
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::size_type
	segmented_vector<T, Count, Allocator>::segment_count() const
	{
		return mSegmentCount;
	}

	template <typename T, size_t Count, typename Allocator>
	inline T&
	segmented_vector<T, Count, Allocator>::front()
	{
		return mFirstSegment->mData[0];
	}

	template <typename T, size_t Count, typename Allocator>
	inline T&
	segmented_vector<T, Count, Allocator>::back()
	{
		segment_type* lastSegment = mLastSegment;
		return lastSegment->mData[lastSegment->mSize-1];
	}

	template <typename T, size_t Count, typename Allocator>
	inline bool
	segmented_vector<T, Count, Allocator>::empty() const
	{
		return mFirstSegment == 0;
	}

	template <typename T, size_t Count, typename Allocator>
	inline void
	segmented_vector<T, Count, Allocator>::clear()
	{
		if (segment_type* segment = mFirstSegment)
		{
			while (segment != mLastSegment)
			{
				segment_type* nextSegment = segment->mNext;
				segment->~segment_type();
				EASTLFree(mAllocator, segment, sizeof(segment_type));
				segment = nextSegment;
			}
			for (T* i = segment->mData, *e = segment->mData + segment->mSize; i!=e; ++i)
				i->~T();
			EASTLFree(mAllocator, segment, sizeof(segment_type));
			mFirstSegment = 0;
			mLastSegment = 0;
			mSegmentCount = 0;
		}
	}

	template <typename T, size_t Count, typename Allocator>
	inline T&
	segmented_vector<T, Count, Allocator>::push_back()
	{
		return *(new (DoPushBack()) T());
	}

	template <typename T, size_t Count, typename Allocator>
	inline T&
	segmented_vector<T, Count, Allocator>::push_back(const T& value)
	{
		return *(new (DoPushBack()) T(value));
	}

	template <typename T, size_t Count, typename Allocator>
	inline void*
	segmented_vector<T, Count, Allocator>::push_back_uninitialized()
	{
		return DoPushBack();
	}

	template <typename T, size_t Count, typename Allocator>
	inline void
	segmented_vector<T, Count, Allocator>::pop_back()
	{
		segment_type* lastSegment = mLastSegment;
        #if EASTL_ASSERT_ENABLED
            if(EASTL_UNLIKELY(!lastSegment))
                EASTL_FAIL_MSG("segmented_vector::pop_back -- segmented vector is empty");
        #endif
		--lastSegment->mSize;
		(lastSegment->mData + lastSegment->mSize)->T::~T();

		if (!lastSegment->mSize)
		{
			--mSegmentCount;
			mLastSegment = (segment_type*)(lastSegment->mPrev & (~segment_type::kIsLastSegment));
			EASTLFree(mAllocator, lastSegment, sizeof(segment_type));
			if (mLastSegment)
			{
				mLastSegment->mPrev |= segment_type::kIsLastSegment;
				mLastSegment->mSize = Count;
			}
			else
				mFirstSegment = 0;
		}
	}

	template <typename T, size_t Count, typename Allocator>
	inline void
	segmented_vector<T, Count, Allocator>::erase_unsorted(segment_type& segment, typename segment_type::iterator it)
	{
		EA_UNUSED(segment);

		// Never assign the last element to itself: an operator= that does not handle self-assignment
		// (a "steal" implementation would read the value it just released) is applied here and the
		// object is destroyed right below anyway.
		if(it != &back())
			*it = back();
		pop_back();
	}

	template <typename T, size_t Count, typename Allocator>
	inline typename segmented_vector<T, Count, Allocator>::iterator
	segmented_vector<T, Count, Allocator>::erase_unsorted(const iterator& i)
	{
		if(EASTL_UNLIKELY(mLastSegment == nullptr)) // empty container: the segment dereference below would be a null deref
		{
			EASTL_FAIL_MSG("segmented_vector::erase_unsorted -- empty container");
			return end();
		}

		iterator ret(i);

		// If we erase the last element then the erased slot stops being part of the vector and
		// the returned iterator has to become end(), no matter how big its segment was.
		const bool bIsLastElement = (i.mSegment == mLastSegment) && (i.mCurrent == (mLastSegment->end() - 1));

		if(!bIsLastElement) // see the private overload: no self-assignment on the last element
			*i = back();
		pop_back();

		if(bIsLastElement)
		{	// same representation as segmented_vector::end(), so no member of the result dangles
			ret.mCurrent = 0;
			ret.mEnd     = 0;
			ret.mSegment = 0;
		}
		return ret;
	}

	template <typename T, size_t Count, typename Allocator>
	void
	segmented_vector<T, Count, Allocator>::swap(this_type& other)
	{
		allocator_type tempAllocator(mAllocator);
		segment_type* tempFirstSegment = mFirstSegment;
		segment_type* tempLastSegment = mLastSegment;
		size_type tempSegmentCount = mSegmentCount;

		mAllocator = other.mAllocator;
		mFirstSegment = other.mFirstSegment;
		mLastSegment = other.mLastSegment;
		mSegmentCount = other.mSegmentCount;

		other.mAllocator = tempAllocator;
		other.mFirstSegment = tempFirstSegment;
		other.mLastSegment = tempLastSegment;
		other.mSegmentCount = tempSegmentCount;
	}

	template <typename T, size_t Count, typename Allocator>
	segment<T, Count, Allocator>*
	segmented_vector<T, Count, Allocator>::DoAllocSegment(segment_type* prevSegment)
	{
		++mSegmentCount;
		segment_type* segment = (segment_type*)allocate_memory(mAllocator, sizeof(segment_type), EASTL_ALIGN_OF(segment_type), 0);
		segment->mPrev = uintptr_t(prevSegment) | segment_type::kIsLastSegment;
		segment->mSize = 1;
		return segment;
	}

	template <typename T, size_t Count, typename Allocator>
	inline void*
	segmented_vector<T, Count, Allocator>::DoPushBack()
	{
		if (segment_type* segment = mLastSegment)
		{
			size_type size = segment->mSize;
			if (size < Count)
			{
				++segment->mSize;
				return segment->mData + size;
			}
			else
			{
				segment_type* lastSegment = mLastSegment;
				segment_type* newSegment = mLastSegment = DoAllocSegment(mLastSegment);
				lastSegment->mPrev &= ~segment_type::kIsLastSegment;
				lastSegment->mNext = newSegment;
				return newSegment->mData;
			}
		}
		else
		{
			segment = mFirstSegment = mLastSegment = DoAllocSegment(0);
			return segment->mData;
		}
	}

	template<typename T, size_t Count, typename Allocator>
    inline bool operator==(const segmented_vector_iterator<const T, Count, Allocator>& a, const segmented_vector_iterator<const T, Count, Allocator>& b)
    {
        return a.mCurrent == b.mCurrent;
    }


	template<typename T, size_t Count, typename Allocator>
    inline bool operator!=(const segmented_vector_iterator<const T, Count, Allocator>& a, const segmented_vector_iterator<const T, Count, Allocator>& b)
    {
        return a.mCurrent != b.mCurrent;
    }

	template<typename T, size_t Count, typename Allocator>
    inline bool operator==(const segmented_vector_iterator<T, Count, Allocator>& a, const segmented_vector_iterator<T, Count, Allocator>& b)
    {
        return a.mCurrent == b.mCurrent;
    }


	template<typename T, size_t Count, typename Allocator>
    inline bool operator!=(const segmented_vector_iterator<T, Count, Allocator>& a, const segmented_vector_iterator<T, Count, Allocator>& b)
    {
        return a.mCurrent != b.mCurrent;
    }
}

#endif
