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
// as_gc.h
//
// The garbage collector is used to resolve cyclic references
//



#ifndef AS_GC_H
#define AS_GC_H

#include "as_config.h"
#include "as_array.h"
#include "as_thread.h"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

BEGIN_AS_NAMESPACE

class asCScriptEngine;
class asCObjectType;

class asCGarbageCollector
{
public:
	asCGarbageCollector();
	~asCGarbageCollector();

	int    GarbageCollect(asDWORD flags, asUINT iterations);
	void   GetStatistics(asUINT *currentSize, asUINT *totalDestroyed, asUINT *totalDetected, asUINT *newObjects, asUINT *totalNewDestroyed) const;
	// Starsector 定制：热路径内联只读对象总数，免除 GetStatistics 跨 TU 调用。
	asUINT GetCurrentObjectCountFast() const { return (asUINT)(gcNewObjects.GetLength() + gcOldObjects.GetLength()); }
	// Java 桥的同一对象图由多个引擎共用，未增长的脚本调用按图累计后台扫描机会。
	bool   DueForSharedIdleStep() { return (idleExecutions.fetch_add(1, std::memory_order_relaxed) & 255u) == 0; }
	void   GCEnumCallback(void *reference);
	void   SetObjectAlias(void *alias, void *object);
	int    AddScriptObjectToGC(void *obj, asCObjectType *objType);
	int    GetObjectInGC(asUINT idx, asUINT *seqNbr, void **obj, asITypeInfo **type);

	int    ReportAndReleaseUndestroyedObjects(asCScriptEngine *closingEngine);
	bool   EnterEngineShutdown(asCScriptEngine *closingEngine);
	void   LeaveEngineShutdown();
	void   DrainDeferredShutdowns();

	asCScriptEngine *engine;

	// Callback for when circular reference are detected
	asCIRCULARREFFUNC_t circularRefDetectCallbackFunc;
	void *              circularRefDetectCallbackParam;

protected:
	struct asSObjTypePair {void *obj; asCObjectType *type; asUINT seqNbr;};
	struct GCMapEntry
	{
		void *obj;
		int count;
		asCObjectType *type;
		bool alive;
	};

	enum egcDestroyState
	{
		destroyGarbage_init = 0,
		destroyGarbage_loop,
		destroyGarbage_haveMore
	};

	enum egcDetectState
	{
		clearCounters_init = 0,
		clearCounters_loop,
		buildMap_init,
		buildMap_loop,
		countReferences_init,
		countReferences_loop,
		detectGarbage_init,
		detectGarbage_loop1,
		detectGarbage_loop2,
		verifyUnmarked_init,
		verifyUnmarked_loop,
		breakCircles_init,
		breakCircles_loop,
		breakCircles_haveGarbage
	};

	int            DestroyNewGarbage();
	int            DestroyOldGarbage();
	int            IdentifyGarbageWithCyclicRefs();
	asSObjTypePair GetNewObjectAtIdx(int idx);
	asSObjTypePair GetOldObjectAtIdx(int idx);
	void           RemoveNewObjectAtIdx(int idx);
	void           RemoveOldObjectAtIdx(int idx);
	void           RemoveObjectAliases(void *object);
	void           RemoveObjectAlias(void *alias);
	void           MoveObjectToOldList(int idx);
	void           MoveAllObjectsToOldList();

	// Holds all the objects known by the garbage collector
	asCArray<asSObjTypePair>           gcNewObjects;
	asCArray<asSObjTypePair>           gcOldObjects;

	// This array temporarily holds references to objects known to be live objects
	asCArray<void*>                    liveObjects;

	// Starsector：使用连续数组与开放寻址桶表替代红黑树节点池，保持增量状态机语义并消除指针追逐。
	std::vector<GCMapEntry>            gcMapEntries;
	std::vector<asUINT>                gcMapBuckets;
	// 仅转换接口地址，不持有对象；实际节点退出共享 GC 图时删除所有对应别名。
	std::unordered_map<void*, void*>   objectAliases;
	// 反向索引也只保存地址；回收节点时只处理该节点的接口别名。
	std::unordered_multimap<void*, void*> aliasesByObject;
	// Starsector：在 gcCritical 内同步维护别名计数，空表时免除逐边枚举锁。
	std::atomic<std::size_t>           objectAliasCount{0};
	// Starsector：仅在别名被移除或改绑时递增，供线程局部已登记别名快速判重免锁返回。
	std::atomic<std::uint64_t>         objectAliasRemovalEpoch{1};

	// State variables
	egcDestroyState                    destroyNewState;
	egcDestroyState                    destroyOldState;
	asUINT                             destroyNewIdx;
	asUINT                             destroyOldIdx;
	asUINT                             numDestroyed;
	asUINT                             numNewDestroyed;
	egcDetectState                     detectState;
	asUINT                             detectIdx;
	asUINT                             numDetected;
	asUINT                             numAdded;
	std::atomic<asUINT>                idleExecutions{0};
	std::atomic<asUINT>                addStepCounter{0};
	asUINT                             seqAtSweepStart[3];
	asUINT                             gcMapCursorIdx;
	bool                               isProcessing;

	static std::size_t HashGCPtr(void *ptr)
	{
		return static_cast<std::size_t>((reinterpret_cast<std::uintptr_t>(ptr) * 11400714819323198485ULL) >> 32);
	}
	bool        GCMapInsert(void *obj, int count, asCObjectType *type);
	GCMapEntry *GCMapFind(void *obj);
	void        GCMapClear();
	// GC 回调可释放最后一个运行时；本次遍历退出后才允许卸载它的类型。
	asCArray<asCScriptEngine*> deferredShutdowns;

	// Critical section for multithreaded access
	DECLARECRITICALSECTION(gcCritical)   // Used for adding/removing objects
	// Java 桥：关闭阶段在同一线程再次执行 GC；跨线程仍只能尝试进入，不能等待原生字段锁。
	std::recursive_mutex gcCollecting;
};

END_AS_NAMESPACE

#endif
