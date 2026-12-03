/*
   AngelCode Scripting Library
   Copyright (c) 2003-2018 Andreas Jonsson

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
// as_gc.cpp
//
// The implementation of the garbage collector
//


#include <stdlib.h>
#include <algorithm>

#include "as_gc.h"
#include "as_scriptengine.h"
#include "as_scriptobject.h"
#include "as_texts.h"

BEGIN_AS_NAMESPACE

namespace
{
inline void GCAddRef(void *obj, asCObjectType *type)
{
	if( type->beh.fastAddRef )
		type->beh.fastAddRef(obj);
	else
		type->engine->CallObjectMethod(obj, type->beh.addref);
}

inline void GCRelease(void *obj, asCObjectType *type)
{
	if( type->beh.fastRelease )
		type->beh.fastRelease(obj);
	else
		type->engine->CallObjectMethod(obj, type->beh.release);
}

inline int GCGetRefCount(void *obj, asCObjectType *type)
{
	if( type->beh.fastGcGetRefCount )
		return type->beh.fastGcGetRefCount(obj);
	return type->engine->CallObjectMethodRetInt(obj, type->beh.gcGetRefCount);
}

inline void GCSetFlag(void *obj, asCObjectType *type)
{
	if( type->beh.fastGcSetFlag )
		type->beh.fastGcSetFlag(obj);
	else
		type->engine->CallObjectMethod(obj, type->beh.gcSetFlag);
}

inline bool GCGetFlag(void *obj, asCObjectType *type)
{
	if( type->beh.fastGcGetFlag )
		return type->beh.fastGcGetFlag(obj);
	return type->engine->CallObjectMethodRetBool(obj, type->beh.gcGetFlag);
}
} // namespace

asCGarbageCollector::asCGarbageCollector()
{
	engine          = 0;
	detectState     = clearCounters_init;
	destroyNewState = destroyGarbage_init;
	destroyOldState = destroyGarbage_init;
	destroyNewIdx   = 0;
	destroyOldIdx   = 0;
	numDestroyed    = 0;
	numNewDestroyed = 0;
	detectIdx       = 0;
	numDetected     = 0;
	numAdded        = 0;
	gcMapCursorIdx  = 0;
	isProcessing    = false;

	seqAtSweepStart[0] = 0;
	seqAtSweepStart[1] = 0;
	seqAtSweepStart[2] = 0;

	circularRefDetectCallbackFunc  = 0;
	circularRefDetectCallbackParam = 0;
}

asCGarbageCollector::~asCGarbageCollector()
{
}

int asCGarbageCollector::AddScriptObjectToGC(void *obj, asCObjectType *objType)
{
	if( obj == 0 || objType == 0 )
	{
		engine->WriteMessage("", 0, 0, asMSGTYPE_ERROR, TXT_GC_RECEIVED_NULL_PTR);
		return asINVALID_ARG;
	}

	GCAddRef(obj, objType);
	asSObjTypePair ot = {obj, objType, 0};

	// Invoke the garbage collector to destroy a little garbage as new comes in
	// This will maintain the number of objects in the GC at a maintainable level without
	// halting the application, and without burdening the application with manually invoking the 
	// garbage collector.
	if( objType->engine->ep.autoGarbageCollect && gcNewObjects.GetLength() )
	{
		// If the GC is already processing in another thread, then don't try this again
		if( gcCollecting.try_lock() )
		{
			// Skip this if the GC is already running in this thread
			if( !isProcessing )
			{
				isProcessing = true;

				if( gcOldObjects.GetLength() )
				{
					IdentifyGarbageWithCyclicRefs();
					DestroyOldGarbage();
				}

				int iter = (int)gcNewObjects.GetLength();
				if( iter > 10 ) iter = 10;
				while( iter-- > 0 )
					DestroyNewGarbage();

				isProcessing = false;
			}

			gcCollecting.unlock();
		}
	}

	// Add the data to the gcObjects array in a critical section as
	// another thread might be calling this method at the same time
	ENTERCRITICALSECTION(gcCritical);
	ot.seqNbr = numAdded++;
	gcNewObjects.PushLast(ot);
	LEAVECRITICALSECTION(gcCritical);

	return ot.seqNbr;
}

int asCGarbageCollector::GetObjectInGC(asUINT idx, asUINT *seqNbr, void **obj, asITypeInfo **type)
{
	if( seqNbr ) *seqNbr = 0;
	if( obj )    *obj    = 0;
	if( type )   *type   = 0;

	ENTERCRITICALSECTION(gcCritical);
	asSObjTypePair *o = 0;
	asUINT newObjs = asUINT(gcNewObjects.GetLength());
	if( idx < newObjs )
		o = &gcNewObjects[idx];
	else if( idx < gcOldObjects.GetLength() + newObjs )
		o = &gcOldObjects[idx-newObjs];
	else
	{
		LEAVECRITICALSECTION(gcCritical);
		return asINVALID_ARG;
	}
	if( seqNbr ) *seqNbr = o->seqNbr;
	if( obj )    *obj    = o->obj;
	if( type )   *type   = o->type;
	LEAVECRITICALSECTION(gcCritical);

	return asSUCCESS;
}

// TODO: Should have a flag to tell the garbage collector to automatically determine how many iterations are needed
//       It should then gather statistics such as how many objects has been created since last run, and how many objects
//       are destroyed per iteration, and how many objects are detected as cyclic garbage per iteration.
//       It should try to reach a stable number of objects, i.e. so that on average the number of objects added to 
//       the garbage collector is the same as the number of objects destroyed. And it should try to minimize the number
//       of iterations of detections that must be executed per cycle while still identifying the cyclic garbage
//       These variables should also be available for inspection through the gcstatistics.
int asCGarbageCollector::GarbageCollect(asDWORD flags, asUINT iterations)
{
	// If the GC is already processing in another thread, then don't enter here again
	if( gcCollecting.try_lock() )
	{
		// If the GC is already processing in this thread, then don't enter here again
		if( isProcessing ) 
		{	
			gcCollecting.unlock();
			return 1;
		}

		isProcessing = true;

		bool doDetect  = (flags & asGC_DETECT_GARBAGE)  || !(flags & asGC_DESTROY_GARBAGE);
		bool doDestroy = (flags & asGC_DESTROY_GARBAGE) || !(flags & asGC_DETECT_GARBAGE);

		if( flags & asGC_FULL_CYCLE )
		{
			// Reset the state
			if( doDetect )
			{
				// Move all new objects to the old list, so we guarantee that all is detected
				MoveAllObjectsToOldList();
				detectState  = clearCounters_init;
			}
			if( doDestroy )
			{
				destroyNewState = destroyGarbage_init;
				destroyOldState = destroyGarbage_init;
			}

			// The full cycle only works with the objects in the old list so that the
			// set of objects scanned for garbage is fixed even if new objects are added
			// by other threads in parallel.
			unsigned int count = (unsigned int)(gcOldObjects.GetLength());
			for(;;)
			{
				// Detect all garbage with cyclic references
				if( doDetect )
					while( IdentifyGarbageWithCyclicRefs() == 1 ) {}

				// Now destroy all known garbage
				if( doDestroy )
				{
					if( !doDetect )
						while( DestroyNewGarbage() == 1 ) {}
					while( DestroyOldGarbage() == 1 ) {}
				}

				// Run another iteration if any garbage was destroyed
				if( count != (unsigned int)(gcOldObjects.GetLength()) )
					count = (unsigned int)(gcOldObjects.GetLength());
				else
					break;
			}

			isProcessing = false;
			gcCollecting.unlock();
			return 0;
		}
		else
		{
			while( iterations-- > 0 )
			{
				// Destroy the garbage that we know of
				if( doDestroy )
				{
					DestroyNewGarbage();
					DestroyOldGarbage();
				}

				// Run another incremental step of the identification of cyclic references
				if( doDetect && gcOldObjects.GetLength() > 0 )
					IdentifyGarbageWithCyclicRefs();
			}
		}

		isProcessing = false;
		gcCollecting.unlock();
	}
	
	// Return 1 to indicate that the cycle wasn't finished
	return 1;
}

// TODO: Additional statistics to gather
//
//       - How many objects are added on average between each destroyed object
//       - How many objects are added on average between each detected object
//       - how many iterations are needed for each destroyed object
//       - how many iterations are needed for each detected object
//
//       The average must have a decay so that long running applications will not suffer
//       from objects being created early on in the application and then never destroyed.
//
//       This ought to be possible to accomplish by holding two buckets.
//       Numbers will be accumulated in one bucket while the other is held fixed.
//       When returning the average it should use a weighted average between the two buckets using the size as weight.
//       When a bucket is filled up, the buckets are switched, and then new bucket is emptied to gather new statistics.
void asCGarbageCollector::GetStatistics(asUINT *currentSize, asUINT *totalDestroyed, asUINT *totalDetected, asUINT *newObjects, asUINT *totalNewDestroyed) const
{
	// It is not necessary to protect this with critical sections, however
	// as it is not protected the variables can be filled in slightly different
	// moments and might not match perfectly when inspected by the application
	// afterwards.

	if( currentSize )
		*currentSize = (asUINT)(gcNewObjects.GetLength() + gcOldObjects.GetLength());

	if( totalDestroyed )
		*totalDestroyed = numDestroyed;

	if( totalDetected )
		*totalDetected = numDetected;

	if( newObjects )
		*newObjects = (asUINT)gcNewObjects.GetLength();

	if( totalNewDestroyed )
		*totalNewDestroyed = numNewDestroyed;
}

asCGarbageCollector::asSObjTypePair asCGarbageCollector::GetNewObjectAtIdx(int idx)
{
	// We need to protect this access with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	asSObjTypePair gcObj = gcNewObjects[idx];
	LEAVECRITICALSECTION(gcCritical);

	return gcObj;
}

asCGarbageCollector::asSObjTypePair asCGarbageCollector::GetOldObjectAtIdx(int idx)
{
	// We need to protect this access with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	asSObjTypePair gcObj = gcOldObjects[idx];
	LEAVECRITICALSECTION(gcCritical);

	return gcObj;
}

void asCGarbageCollector::RemoveNewObjectAtIdx(int idx)
{
	// We need to protect this update with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	RemoveObjectAliases(gcNewObjects[idx].obj);
	if( idx == (int)gcNewObjects.GetLength() - 1)
		gcNewObjects.PopLast();
	else
		gcNewObjects[idx] = gcNewObjects.PopLast();
	LEAVECRITICALSECTION(gcCritical);
}

void asCGarbageCollector::RemoveOldObjectAtIdx(int idx)
{
	// We need to protect this update with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	RemoveObjectAliases(gcOldObjects[idx].obj);
	if( idx == (int)gcOldObjects.GetLength() - 1)
		gcOldObjects.PopLast();
	else
		gcOldObjects[idx] = gcOldObjects.PopLast();
	LEAVECRITICALSECTION(gcCritical);
}

void asCGarbageCollector::MoveObjectToOldList(int idx)
{
	// We need to protect this update with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	gcOldObjects.PushLast(gcNewObjects[idx]);
	if( idx == (int)gcNewObjects.GetLength() - 1)
		gcNewObjects.PopLast();
	else
		gcNewObjects[idx] = gcNewObjects.PopLast();
	LEAVECRITICALSECTION(gcCritical);
}

void asCGarbageCollector::MoveAllObjectsToOldList()
{
	// We need to protect this update with a critical section as
	// another thread might be appending an object at the same time
	ENTERCRITICALSECTION(gcCritical);
	if( gcOldObjects.Concatenate(gcNewObjects) )
		gcNewObjects.SetLength(0);
	LEAVECRITICALSECTION(gcCritical);
}

int asCGarbageCollector::DestroyNewGarbage()
{
	// This function will only be called within the critical section gcCollecting
	asASSERT(isProcessing);

	for(;;)
	{
		switch( destroyNewState )
		{
		case destroyGarbage_init:
		{
			// If there are no objects to be freed then don't start
			if( gcNewObjects.GetLength() == 0 )
				return 0;

			// Update the seqAtSweepStart which is used to determine when 
			// to move an object from the new set to the old set
			seqAtSweepStart[0] = seqAtSweepStart[1];
			seqAtSweepStart[1] = seqAtSweepStart[2];
			seqAtSweepStart[2] = numAdded;

			destroyNewIdx = (asUINT)-1;
			destroyNewState = destroyGarbage_loop;
		}
		break;

		case destroyGarbage_loop:
		case destroyGarbage_haveMore:
		{
			// If the refCount has reached 1, then only the GC still holds a
			// reference to the object, thus we don't need to worry about the
			// application touching the objects during collection.

			// Destroy all objects that have refCount == 1. If any objects are
			// destroyed, go over the list again, because it may have made more
			// objects reach refCount == 1.
			if( ++destroyNewIdx < gcNewObjects.GetLength() )
			{
				asSObjTypePair gcObj = GetNewObjectAtIdx(destroyNewIdx);
				if( GCGetRefCount(gcObj.obj, gcObj.type) == 1 )
				{
					// Release the object immediately

					// Make sure the refCount is really 0, because the
					// destructor may have increased the refCount again.
					bool addRef = false;
					if( gcObj.type->flags & asOBJ_SCRIPT_OBJECT )
					{
						// Script objects may actually be resurrected in the destructor
						int refCount = ((asCScriptObject*)gcObj.obj)->asCScriptObject::Release();
						if( refCount > 0 ) addRef = true;
					}
					else
						GCRelease(gcObj.obj, gcObj.type);

					// Was the object really destroyed?
					if( !addRef )
					{
						numDestroyed++;
						numNewDestroyed++;
						RemoveNewObjectAtIdx(destroyNewIdx);
						destroyNewIdx--;
					}
					else
					{
						// Since the object was resurrected in the
						// destructor, we must add our reference again
						GCAddRef(gcObj.obj, gcObj.type);
					}

					destroyNewState = destroyGarbage_haveMore;
				}
				// Check if this object has been inspected 3 times already, and if so move it to the 
				// set of old objects that are less likely to become garbage in a short time
				// TODO: Is 3 really a good value? Should the number of times be dynamic? 
				else if( gcObj.seqNbr < seqAtSweepStart[0] )
				{
					// We've already verified this object multiple times. It is likely
					// to live for quite a long time so we'll move it to the list if old objects
					MoveObjectToOldList(destroyNewIdx);
					destroyNewIdx--;
				}

				// Allow the application to work a little
				return 1;
			}
			else
			{
				if( destroyNewState == destroyGarbage_haveMore )
				{
					// Restart the cycle
					destroyNewState = destroyGarbage_init;
				}
				else
				{
					// Restart the cycle
					destroyNewState = destroyGarbage_init;

					// Return 0 to tell the application that there 
					// is no more garbage to destroy at the moment
					return 0;
				}
			}
		}
		break;
		}
	}

	// Shouldn't reach this point
	UNREACHABLE_RETURN;
}

bool asCGarbageCollector::EnterEngineShutdown(asCScriptEngine *closingEngine)
{
    // 关闭请求可能来自持有原生对象锁的线程，不能等待正在枚举该对象的 GC。
    if( !gcCollecting.try_lock() )
    {
        ENTERCRITICALSECTION(gcCritical);
        deferredShutdowns.PushLast(closingEngine);
        LEAVECRITICALSECTION(gcCritical);
        return false;
    }
    if( isProcessing )
    {
        ENTERCRITICALSECTION(gcCritical);
        deferredShutdowns.PushLast(closingEngine);
        LEAVECRITICALSECTION(gcCritical);
        gcCollecting.unlock();
        return false;
    }
    return true;
}

void asCGarbageCollector::LeaveEngineShutdown()
{
    gcCollecting.unlock();
}

void asCGarbageCollector::DrainDeferredShutdowns()
{
    if( !gcCollecting.try_lock() ) return;
    if( !isProcessing )
    {
        for(;;)
        {
            ENTERCRITICALSECTION(gcCritical);
            asCScriptEngine *closingEngine = deferredShutdowns.GetLength() ? deferredShutdowns.PopLast() : 0;
            LEAVECRITICALSECTION(gcCritical);
            if( !closingEngine ) break;
            closingEngine->ShutDownAndRelease();
        }
    }
    gcCollecting.unlock();
}

int asCGarbageCollector::ReportAndReleaseUndestroyedObjects(asCScriptEngine *closingEngine)
{
	// This function will only be called as the engine is shutting down

	// 共享图中仍可有其他引擎的活对象，关闭只移除本引擎节点。
	MoveAllObjectsToOldList();
	int items = 0;
	for( asUINT n = 0; n < gcOldObjects.GetLength(); n++ )
	{
		asSObjTypePair gcObj = GetOldObjectAtIdx(n);
		if( gcObj.type->engine != closingEngine ) continue;

		int refCount = 0;
		if( gcObj.type->beh.gcGetRefCount && closingEngine->scriptFunctions[gcObj.type->beh.gcGetRefCount] )
			refCount = gcObj.type->engine->CallObjectMethodRetInt(gcObj.obj, gcObj.type->beh.gcGetRefCount);

		// Report the object as not being properly destroyed
		asCString msg;
		msg.Format(TXT_d_GC_CANNOT_FREE_OBJ_OF_TYPE_s_REF_COUNT_d, gcObj.seqNbr, gcObj.type->name.AddressOf(), refCount - 1);
		closingEngine->WriteMessage("", 0, 0, asMSGTYPE_ERROR, msg.AddressOf());

		// Add additional info for builtin types
		if( gcObj.type->name == "$func" )
		{
			// Unfortunately we can't show the function declaration here, because the engine may have released the parameter list already so the declaration would only be misleading
			// We need to show the function type too as for example delegates do not have a name
			msg.Format(TXT_PREV_FUNC_IS_NAMED_s_TYPE_IS_d, reinterpret_cast<asCScriptFunction*>(gcObj.obj)->GetName(), reinterpret_cast<asCScriptFunction*>(gcObj.obj)->GetFuncType());
			closingEngine->WriteMessage("", 0, 0, asMSGTYPE_INFORMATION, msg.AddressOf());
		}
		else if( gcObj.type->name == "$obj" )
		{
			msg.Format(TXT_PREV_TYPE_IS_NAMED_s, reinterpret_cast<asCObjectType*>(gcObj.obj)->GetName());
			closingEngine->WriteMessage("", 0, 0, asMSGTYPE_INFORMATION, msg.AddressOf());
		}

		RemoveOldObjectAtIdx(n--);

		// Release the reference that the GC holds if the release functions is still available
		if( gcObj.type->beh.release && closingEngine->scriptFunctions[gcObj.type->beh.release] )
			gcObj.type->engine->CallObjectMethod(gcObj.obj, gcObj.type->beh.release);

		items++;
	}
	return items;
}

int asCGarbageCollector::DestroyOldGarbage()
{
	// This function will only be called within the critical section gcCollecting
	asASSERT(isProcessing);

	for(;;)
	{
		switch( destroyOldState )
		{
		case destroyGarbage_init:
		{
			// If there are no objects to be freed then don't start
			if( gcOldObjects.GetLength() == 0 )
				return 0;

			destroyOldIdx = (asUINT)-1;
			destroyOldState = destroyGarbage_loop;
		}
		break;

		case destroyGarbage_loop:
		case destroyGarbage_haveMore:
		{
			// If the refCount has reached 1, then only the GC still holds a
			// reference to the object, thus we don't need to worry about the
			// application touching the objects during collection.

			// Destroy all objects that have refCount == 1. If any objects are
			// destroyed, go over the list again, because it may have made more
			// objects reach refCount == 1.
			if( ++destroyOldIdx < gcOldObjects.GetLength() )
			{
				asSObjTypePair gcObj = GetOldObjectAtIdx(destroyOldIdx);

				if( gcObj.type->beh.gcGetRefCount == 0 )
				{
					// If circular references are formed with registered types that hasn't 
					// registered the GC behaviours, then the engine may be forced to free
					// the object type before the actual object instance. In this case we
					// will be forced to skip the destruction of the objects, so as not to 
					// crash the application.
					asCString msg;
					msg.Format(TXT_d_GC_CANNOT_FREE_OBJ_OF_TYPE_s, gcObj.seqNbr, gcObj.type->name.AddressOf());
					engine->WriteMessage("", 0, 0, asMSGTYPE_ERROR, msg.AddressOf());

					// Just remove the object, as we will not bother to destroy it
					numDestroyed++;
					RemoveOldObjectAtIdx(destroyOldIdx);
					destroyOldIdx--;
				}
				else if( GCGetRefCount(gcObj.obj, gcObj.type) == 1 )
				{
					// Release the object immediately

					// Make sure the refCount is really 0, because the
					// destructor may have increased the refCount again.
					bool addRef = false;
					if( gcObj.type->flags & asOBJ_SCRIPT_OBJECT )
					{
						// Script objects may actually be resurrected in the destructor
						int refCount = ((asCScriptObject*)gcObj.obj)->asCScriptObject::Release();
						if( refCount > 0 ) addRef = true;
					}
					else
						GCRelease(gcObj.obj, gcObj.type);

					// Was the object really destroyed?
					if( !addRef )
					{
						numDestroyed++;
						RemoveOldObjectAtIdx(destroyOldIdx);
						destroyOldIdx--;
					}
					else
					{
						// Since the object was resurrected in the
						// destructor, we must add our reference again
						GCAddRef(gcObj.obj, gcObj.type);
					}

					destroyOldState = destroyGarbage_haveMore;
				}

				// Allow the application to work a little
				return 1;
			}
			else
			{
				if( destroyOldState == destroyGarbage_haveMore )
				{
					// Restart the cycle
					destroyOldState = destroyGarbage_init;
				}
				else
				{
					// Restart the cycle
					destroyOldState = destroyGarbage_init;

					// Return 0 to tell the application that there 
					// is no more garbage to destroy at the moment
					return 0;
				}
			}
		}
		break;
		}
	}

	// Shouldn't reach this point
	UNREACHABLE_RETURN;
}

bool asCGarbageCollector::GCMapInsert(void *obj, int count, asCObjectType *type)
{
	asASSERT(isProcessing);

	if( (gcMapEntries.size() + 1) * 2 > gcMapBuckets.size() )
	{
		std::size_t newCap = gcMapBuckets.empty() ? 256 : gcMapBuckets.size() * 2;
		while( (gcMapEntries.size() + 1) * 2 > newCap )
			newCap *= 2;
		gcMapBuckets.assign(newCap, 0u);
		const std::size_t mask = newCap - 1;
		for( asUINT i = 0; i < static_cast<asUINT>(gcMapEntries.size()); ++i )
		{
			std::size_t slot = HashGCPtr(gcMapEntries[i].obj) & mask;
			while( gcMapBuckets[slot] != 0 )
				slot = (slot + 1) & mask;
			gcMapBuckets[slot] = i + 1;
		}
	}

	const std::size_t mask = gcMapBuckets.size() - 1;
	std::size_t slot = HashGCPtr(obj) & mask;
	while( gcMapBuckets[slot] != 0 )
	{
		GCMapEntry &existing = gcMapEntries[gcMapBuckets[slot] - 1];
		if( existing.obj == obj )
			return false;
		slot = (slot + 1) & mask;
	}
	gcMapEntries.push_back({obj, count, type, false});
	gcMapBuckets[slot] = static_cast<asUINT>(gcMapEntries.size());
	return true;
}

asCGarbageCollector::GCMapEntry *asCGarbageCollector::GCMapFind(void *obj)
{
	asASSERT(isProcessing);

	if( gcMapBuckets.empty() )
		return 0;
	const std::size_t mask = gcMapBuckets.size() - 1;
	std::size_t slot = HashGCPtr(obj) & mask;
	for(;;)
	{
		const asUINT stored = gcMapBuckets[slot];
		if( stored == 0 )
			return 0;
		GCMapEntry &entry = gcMapEntries[stored - 1];
		if( entry.obj == obj )
			return &entry;
		slot = (slot + 1) & mask;
	}
}

void asCGarbageCollector::GCMapClear()
{
	asASSERT(isProcessing);

	gcMapEntries.clear();
	std::fill(gcMapBuckets.begin(), gcMapBuckets.end(), 0u);
}

int asCGarbageCollector::IdentifyGarbageWithCyclicRefs()
{
	// This function will only be called within the critical section gcCollecting
	asASSERT(isProcessing);

	for(;;)
	{
		switch( detectState )
		{
		case clearCounters_init:
			gcMapCursorIdx = 0;
			detectState = clearCounters_loop;
		break;

		case clearCounters_loop:
		{
			// Decrease reference counter for all objects remaining in the map
			while( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && gcMapEntries[gcMapCursorIdx].alive )
				gcMapCursorIdx++;
			if( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) )
			{
				GCMapEntry &entry = gcMapEntries[gcMapCursorIdx++];
				entry.alive = true;
				GCRelease(entry.obj, entry.type);
				return 1;
			}

			GCMapClear();
			detectState = buildMap_init;
		}
		break;

		case buildMap_init:
			detectIdx = 0;
			detectState = buildMap_loop;
		break;

		case buildMap_loop:
		{
			if( detectIdx < gcOldObjects.GetLength() )
			{
				// Add the gc count for this object
				asSObjTypePair gcObj = GetOldObjectAtIdx(detectIdx);
	
				int refCount = 0;
				if( gcObj.type->beh.gcGetRefCount )
					refCount = GCGetRefCount(gcObj.obj, gcObj.type);

				if( refCount > 1 )
				{
					if( GCMapInsert(gcObj.obj, refCount - 1, gcObj.type) )
					{
						// Increment the object's reference counter when putting it in the map
						GCAddRef(gcObj.obj, gcObj.type);

						// Mark the object so that we can see if it has changed since read
						GCSetFlag(gcObj.obj, gcObj.type);
					}
				}

				detectIdx++; 

				// Let the application work a little
				return 1;
			}
			else
				detectState = countReferences_init;
		}
		break;

		case countReferences_init:
		{
			gcMapCursorIdx = 0;
			detectState = countReferences_loop;
		}
		break;

		case countReferences_loop:
		{
			if( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) )
			{
				const GCMapEntry entry = gcMapEntries[gcMapCursorIdx++];
				if( GCGetFlag(entry.obj, entry.type) )
				{
					entry.type->engine->CallObjectMethod(entry.obj, entry.type->engine, entry.type->beh.gcEnumReferences);
				}

				// Allow the application to work a little
				return 1;
			}
			else
				detectState = detectGarbage_init;
		}
		break;

		case detectGarbage_init:
		{
			gcMapCursorIdx = 0;
			liveObjects.SetLength(0);
			detectState = detectGarbage_loop1;
		}
		break;

		case detectGarbage_loop1:
		{
			while( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && gcMapEntries[gcMapCursorIdx].alive )
				gcMapCursorIdx++;
			if( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) )
			{
				const GCMapEntry &entry = gcMapEntries[gcMapCursorIdx++];
				bool gcFlag = GCGetFlag(entry.obj, entry.type);
				if( !gcFlag || entry.count > 0 )
				{
					liveObjects.PushLast(entry.obj);
				}

				// Allow the application to work a little
				return 1;
			}
			else
				detectState = detectGarbage_loop2;
		}
		break;

		case detectGarbage_loop2:
		{
			if( liveObjects.GetLength() )
			{
				void *gcObj = liveObjects.PopLast();
				GCMapEntry *entry = GCMapFind(gcObj);
				if( entry && !entry->alive )
				{
					asCObjectType *type = entry->type;
					entry->alive = true;

					// We need to decrease the reference count again as we remove the object from the map
					GCRelease(gcObj, type);

					// Enumerate all the object's references so that they too can be marked as alive
					type->engine->CallObjectMethod(gcObj, type->engine, type->beh.gcEnumReferences);
				}

				// Allow the application to work a little
				return 1;
			}
			else
				detectState = verifyUnmarked_init;
		}
		break;

		case verifyUnmarked_init:
			gcMapCursorIdx = 0;
			detectState = verifyUnmarked_loop;
			break;

		case verifyUnmarked_loop:
		{
			while( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && gcMapEntries[gcMapCursorIdx].alive )
				gcMapCursorIdx++;
			if( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) )
			{
				const GCMapEntry &entry = gcMapEntries[gcMapCursorIdx];
				bool gcFlag = GCGetFlag(entry.obj, entry.type);
				if( !gcFlag )
				{
					// The unmarked object was touched, rerun the detectGarbage loop
					detectState = detectGarbage_init;
				}
				else
					gcMapCursorIdx++;

				// Allow the application to work a little
				return 1;
			}
			else
			{
				// No unmarked object was touched, we can now be sure
				// that objects that have gcCount == 0 really is garbage
				detectState = breakCircles_init;
			}
		}
		break;

		case breakCircles_init:
		{
			gcMapCursorIdx = 0;
			while( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && gcMapEntries[gcMapCursorIdx].alive )
				gcMapCursorIdx++;
			detectState = breakCircles_loop;

			if (gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && circularRefDetectCallbackFunc)
			{
				for (asUINT i = gcMapCursorIdx; i < static_cast<asUINT>(gcMapEntries.size()); ++i)
				{
					if (!gcMapEntries[i].alive)
						circularRefDetectCallbackFunc(gcMapEntries[i].type, gcMapEntries[i].obj, circularRefDetectCallbackParam);
				}
			}
		}
		break;

		case breakCircles_loop:
		case breakCircles_haveGarbage:
		{
			while( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) && gcMapEntries[gcMapCursorIdx].alive )
				gcMapCursorIdx++;
			if( gcMapCursorIdx < static_cast<asUINT>(gcMapEntries.size()) )
			{
				numDetected++;
				const GCMapEntry entry = gcMapEntries[gcMapCursorIdx++];
				if( entry.type->flags & asOBJ_SCRIPT_OBJECT )
				{
					reinterpret_cast<asCScriptObject*>(entry.obj)->CallDestructor();
				}
				entry.type->engine->CallObjectMethod(entry.obj, entry.type->engine, entry.type->beh.gcReleaseAllReferences);

				detectState = breakCircles_haveGarbage;

				// Allow the application to work a little
				return 1;
			}
			else
			{
				// If no garbage was detected we can finish now
				if( detectState != breakCircles_haveGarbage )
				{
					// Restart the GC
					detectState = clearCounters_init;
					return 0;
				}
				else
				{
					// Restart the GC
					detectState = clearCounters_init;
					return 1;
				}
			}
		}
		} // switch
	}

	// Shouldn't reach this point
	UNREACHABLE_RETURN;
}

void asCGarbageCollector::SetObjectAlias(void *alias, void *object)
{
	struct CachedObjectAlias
	{
		const asCGarbageCollector *gc;
		void *alias;
		void *object;
		std::uint64_t epoch;
	};
	thread_local CachedObjectAlias tlAliasCache[256]{};
	const auto cacheIndex = ((reinterpret_cast<std::uintptr_t>(alias) >> 4U) ^
	                         (reinterpret_cast<std::uintptr_t>(object) >> 4U)) & 255U;
	if( object && alias != object )
	{
		const std::uint64_t epoch = objectAliasRemovalEpoch.load(std::memory_order_acquire);
		const CachedObjectAlias &cached = tlAliasCache[cacheIndex];
		if( cached.gc == this && cached.alias == alias && cached.object == object && cached.epoch == epoch )
			return;
	}

	// 与对象列表共用原短临界区；两张表都不持有对象或类型。
	ENTERCRITICALSECTION(gcCritical);
#ifndef AS_NO_EXCEPTIONS
	try
#endif
	{
		if( object && alias != object )
		{
			auto previous = objectAliases.find(alias);
			void *oldObject = previous == objectAliases.end() ? 0 : previous->second;
			if( oldObject != object )
			{
				// 先准备反向项；正向登记分配失败时撤掉它，保持原有映射不变。
				auto reverse = aliasesByObject.emplace(object, alias);
#ifndef AS_NO_EXCEPTIONS
				try
#endif
				{
					objectAliases[alias] = object;
					objectAliasCount.store(objectAliases.size(), std::memory_order_release);
				}
#ifndef AS_NO_EXCEPTIONS
				catch(...)
				{
					aliasesByObject.erase(reverse);
					throw;
				}
#endif
				if( oldObject )
				{
					auto range = aliasesByObject.equal_range(oldObject);
					for( auto it = range.first; it != range.second; ++it )
						if( it->second == alias ) { aliasesByObject.erase(it); break; }
					objectAliasRemovalEpoch.fetch_add(1, std::memory_order_release);
				}
			}
			tlAliasCache[cacheIndex] = {this, alias, object, objectAliasRemovalEpoch.load(std::memory_order_relaxed)};
		}
		else RemoveObjectAlias(alias);
	}
#ifndef AS_NO_EXCEPTIONS
	catch(...)
	{
		LEAVECRITICALSECTION(gcCritical);
		throw;
	}
#endif
	LEAVECRITICALSECTION(gcCritical);
}

void asCGarbageCollector::RemoveObjectAlias(void *alias)
{
	// 调用方已持 gcCritical；别名改指/清除同时维护两张借用地址表。
	auto found = objectAliases.find(alias);
	if( found == objectAliases.end() ) return;
	auto range = aliasesByObject.equal_range(found->second);
	for( auto it = range.first; it != range.second; ++it )
		if( it->second == alias ) { aliasesByObject.erase(it); break; }
	objectAliases.erase(found);
	objectAliasCount.store(objectAliases.size(), std::memory_order_release);
	objectAliasRemovalEpoch.fetch_add(1, std::memory_order_release);
}

void asCGarbageCollector::RemoveObjectAliases(void *object)
{
	// 与原扫描同时覆盖“别名地址就是该对象”及“目标是该对象”两种情况。
	// 节点已释放，只比较地址；不改变实际节点释放与 GC 游标的推进顺序。
	if( objectAliasCount.load(std::memory_order_acquire) == 0 ) return;
	RemoveObjectAlias(object);
	auto range = aliasesByObject.equal_range(object);
	bool erasedAny = false;
	for( auto it = range.first; it != range.second; )
	{
		objectAliases.erase(it->second);
		it = aliasesByObject.erase(it);
		erasedAny = true;
	}
	if( erasedAny )
	{
		objectAliasCount.store(objectAliases.size(), std::memory_order_release);
		objectAliasRemovalEpoch.fetch_add(1, std::memory_order_release);
	}
}

void asCGarbageCollector::GCEnumCallback(void *reference)
{
	// This function will only be called within the critical section gcCollecting
	asASSERT(isProcessing);
	if( !reference ) return;
	// AS 字段、dictionaryValue、ref 和数组均可保存接口地址；计数与标记统一归实际节点。
	if( objectAliasCount.load(std::memory_order_acquire) != 0 )
	{
		ENTERCRITICALSECTION(gcCritical);
		auto alias = objectAliases.find(reference);
		if( alias != objectAliases.end() ) reference = alias->second;
		LEAVECRITICALSECTION(gcCritical);
	}

	if( detectState == countReferences_loop )
	{
		if( GCMapEntry *entry = GCMapFind(reference) )
		{
			entry->count--;
		}
	}
	else if( detectState == detectGarbage_loop2 )
	{
		GCMapEntry *entry = GCMapFind(reference);
		if( entry && !entry->alive )
		{
			liveObjects.PushLast(reference);
		}
	}
}

END_AS_NAMESPACE
