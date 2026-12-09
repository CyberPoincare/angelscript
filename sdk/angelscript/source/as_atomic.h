/*
   AngelCode Scripting Library
   Copyright (c) 2003-2013 Andreas Jonsson

   This software is provided 'as-is', without any express or implied 
   warranty. In no event will the authors be held liable for any 
   damages arising from the use of this software.

   Permission is granted to anyone to use this software for any 
   purpose, including commercial applications, and to alter it and 
   redistribute it freely, subject to the following restrictions:

   1. The origin of this software must not be misrepresented; you 
      must not claim that you wrote the original software. If you use
      this software in a product, an acknowledgment in the product 
      documentation would be appreciated but is not required.

   2. Altered source versions must be plainly marked as such, and 
      must not be misrepresented as being the original software.

   3. This notice may not be removed or altered from any source 
      distribution.

   The original version of this library can be located at:
   http://www.angelcode.com/angelscript/

   Andreas Jonsson
   andreas@angelcode.com
*/


//
// as_atomic.h
//
// The asCAtomic class provides methods for performing threadsafe
// operations on a single dword, e.g. reference counting and 
// bitfields.
//



#ifndef AS_ATOMIC_H
#define AS_ATOMIC_H

#include "as_config.h"
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
#include <atomic>
#endif

BEGIN_AS_NAMESPACE

class asCAtomic
{
public:
	asCAtomic() : value(0) {}

	asDWORD get() const
	{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
		return reinterpret_cast<const std::atomic<asDWORD>*>(&value)->load(std::memory_order_relaxed);
#else
		return value;
#endif
	}

	void set(asDWORD val)
	{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
		reinterpret_cast<std::atomic<asDWORD>*>(&value)->store(val, std::memory_order_relaxed);
#else
		value = val;
#endif
	}

	// Increase and return new value
	asDWORD atomicInc()
	{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
		return reinterpret_cast<std::atomic<asDWORD>*>(&value)->fetch_add(1, std::memory_order_relaxed) + 1;
#else
		return ++value;
#endif
	}

	// Decrease and return new value
	asDWORD atomicDec()
	{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
		// Starsector 定制：非零递减只需 release 释放先前读写；仅当归零准备销毁前执行 acquire 栅栏。
		const asDWORD remaining = reinterpret_cast<std::atomic<asDWORD>*>(&value)->fetch_sub(1, std::memory_order_release) - 1;
		if( remaining == 0 )
			std::atomic_thread_fence(std::memory_order_acquire);
		return remaining;
#else
		return --value;
#endif
	}

	bool tryDecIfGreaterThanOne()
	{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
		auto *a = reinterpret_cast<std::atomic<asDWORD>*>(&value);
		asDWORD cur = a->load(std::memory_order_relaxed);
		while( cur > 1 )
		{
			// Starsector 定制：计数 > 1 时绝不销毁对象，只需 release，省去 ARM64 全屏障 casal。
			if( a->compare_exchange_weak(cur, cur - 1, std::memory_order_release, std::memory_order_relaxed) )
				return true;
		}
		return false;
#else
		if( value > 1 ) { --value; return true; }
		return false;
#endif
	}

protected:
	asDWORD value;
};

END_AS_NAMESPACE

#endif
