#ifndef SCRIPTARRAY_H
#define SCRIPTARRAY_H

#ifndef ANGELSCRIPT_H 
// Avoid having to inform include path if header is already include before
#include <angelscript.h>
#endif

// Sometimes it may be desired to use the same method names as used by C++ STL.
// This may for example reduce time when converting code from script to C++ or
// back.
//
//  0 = off
//  1 = on
#ifndef AS_USE_STLNAMES
#define AS_USE_STLNAMES 0
#endif

// Some prefer to use property accessors to get/set the length of the array
// This option registers the accessors instead of the method length()
#ifndef AS_USE_ACCESSORS
#define AS_USE_ACCESSORS 0
#endif

#include <atomic>

BEGIN_AS_NAMESPACE

struct SArrayBuffer
{
	asDWORD maxElements;
	asDWORD numElements;
	asBYTE  data[1];
};
struct SArrayCache;

class CScriptArray
{
public:
	// Set the memory functions that should be used by all CScriptArrays
	static void SetMemoryFunctions(asALLOCFUNC_t allocFunc, asFREEFUNC_t freeFunc);

	// Factory functions
	static CScriptArray *Create(asITypeInfo *ot);
	static CScriptArray *Create(asITypeInfo *ot, asUINT length);
	static CScriptArray *Create(asITypeInfo *ot, asUINT length, void *defaultValue);
	static CScriptArray *Create(asITypeInfo *ot, void *listBuffer);

	// Memory management
	void AddRef() const;
	void Release() const;
	bool TryReleaseFast() const;
	void ClearGcFlagFast() const { if( gcFlag ) gcFlag = false; }

	// Type information
	asITypeInfo *GetArrayObjectType() const;
	int          GetArrayTypeId() const;
	int          GetElementTypeId() const;

	// Get the current size
	asUINT GetSize() const;

	// Returns true if the array is empty
	bool   IsEmpty() const;

	// Pre-allocates memory for elements
	void   Reserve(asUINT maxElements);

	// Resize the array
	void   Resize(asUINT numElements);

	// Get a pointer to an element. Returns 0 if out of bounds
	void       *At(asUINT index);
	const void *At(asUINT index) const;
	void       *AtInContext(asUINT index, asIScriptContext *ctx);
	bool        TryAtFast(asUINT index, void *&outPtr) const;

	// Set value of an element. 
	// The value arg should be a pointer to the value that will be copied to the element.
	// Remember, if the array holds handles the value parameter should be the 
	// address of the handle. The refCount of the object will also be incremented
	void  SetValue(asUINT index, void *value);

	// Copy the contents of one array to another (only if the types are the same)
	CScriptArray &operator=(const CScriptArray&);

	// Compare two arrays
	bool operator==(const CScriptArray &) const;

	// Array manipulation
	void InsertAt(asUINT index, void *value);
	void InsertAt(asUINT index, const CScriptArray &arr);
	void InsertLast(void *value);
	void RemoveAt(asUINT index);
	void RemoveLast();
	void RemoveRange(asUINT start, asUINT count);
	void SortAsc();
	void SortDesc();
	void SortAsc(asUINT startAt, asUINT count);
	void SortDesc(asUINT startAt, asUINT count);
	void Sort(asUINT startAt, asUINT count, bool asc);
	void Sort(asIScriptFunction *less, asUINT startAt, asUINT count);
	void Reverse();
	int  Find(const void *value) const;
	int  Find(asUINT startAt, const void *value) const;
	int  FindByRef(const void *ref) const;
	int  FindByRef(asUINT startAt, const void *ref) const;

	// Return the address of internal buffer for direct manipulation of elements
	void *GetBuffer();
	// Java List 桥接：结构修改计数供宿主复刻 ArrayList.Itr 的 fail-fast 检查。
	asQWORD GetModificationCount() const;
	// Starsector：宿主为同一实际数组挂接Java对象头；不保存元素或改变数组操作。
	void *GetHostObjectIdentity(void *(*create)(), void (*destroy)(void *)) const;

	// GC methods
	int  GetRefCount();
	void SetFlag();
	bool GetFlag();
	void EnumReferences(asIScriptEngine *engine);
	void ReleaseAllHandles(asIScriptEngine *engine);

protected:
	mutable int     refCount;
	mutable bool    gcFlag;
	asITypeInfo    *objType;
	SArrayBuffer   *buffer;
	int             elementSize;
	int             subTypeId;
	asQWORD         modificationCount = 0;
	mutable void *hostObjectIdentity = nullptr;
	mutable void (*destroyHostObjectIdentity)(void *) = nullptr;

	// Constructors
	CScriptArray(asITypeInfo *ot, void *initBuf); // Called from script when initialized with list
	CScriptArray(asUINT length, asITypeInfo *ot);
	CScriptArray(asUINT length, void *defVal, asITypeInfo *ot);
	CScriptArray(const CScriptArray &other);
	virtual ~CScriptArray();

	bool  Less(const void *a, const void *b, bool asc);
	void *GetArrayItemPointer(int index);
	void *GetDataPointer(void *buffer);
	void  Copy(void *dst, void *src);
	void  Swap(void *a, void *b);
	void  Precache();
	bool  CheckMaxSize(asUINT numElements);
	void  Resize(int delta, asUINT at);
	void  CreateBuffer(SArrayBuffer **buf, asUINT numElements);
	void  DeleteBuffer(SArrayBuffer *buf);
	void  CopyBuffer(SArrayBuffer *dst, SArrayBuffer *src);
	void  Construct(SArrayBuffer *buf, asUINT start, asUINT end);
	void  Destruct(SArrayBuffer *buf, asUINT start, asUINT end);
	bool  Equals(const void *a, const void *b, asIScriptContext *ctx, SArrayCache *cache) const;

private:
	void DestroyOnLastRelease() const;
	struct customLess;
};

// Starsector 定制：全平台统一使用 C++17 std::atomic；增引用用 relaxed，非零减引用用 release，归零前加 acquire 栅栏。
inline int scriptArrayAtomicInc(int& value) {
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
	return reinterpret_cast<std::atomic<int>*>(&value)->fetch_add(1, std::memory_order_relaxed) + 1;
#else
	return asAtomicInc(value);
#endif
}
inline int scriptArrayAtomicDec(int& value) {
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
	const int remaining = reinterpret_cast<std::atomic<int>*>(&value)->fetch_sub(1, std::memory_order_release) - 1;
	if( remaining == 0 )
		std::atomic_thread_fence(std::memory_order_acquire);
	return remaining;
#else
	return asAtomicDec(value);
#endif
}
inline asUINT CScriptArray::GetSize() const
{
	return buffer->numElements;
}

inline const void *CScriptArray::At(asUINT index) const
{
	if( buffer == 0 || index >= buffer->numElements )
	{
		// If this is called from a script we raise a script exception
		asIScriptContext *ctx = asGetActiveContext();
		if( ctx )
			ctx->SetException("Index out of bounds");
		return 0;
	}

	if( (subTypeId & asTYPEID_MASK_OBJECT) && !(subTypeId & asTYPEID_OBJHANDLE) )
		return *(void**)(buffer->data + elementSize*index);
	else
		return buffer->data + elementSize*index;
}

inline void *CScriptArray::At(asUINT index)
{
	return const_cast<void*>(const_cast<const CScriptArray *>(this)->At(index));
}

inline void *CScriptArray::AtInContext(asUINT index, asIScriptContext *ctx)
{
	if( buffer == 0 || index >= buffer->numElements )
	{
		if( ctx )
			ctx->SetException("Index out of bounds");
		return 0;
	}
	if( (subTypeId & asTYPEID_MASK_OBJECT) && !(subTypeId & asTYPEID_OBJHANDLE) )
		return *(void**)(buffer->data + elementSize*index);
	else
		return buffer->data + elementSize*index;
}

inline bool CScriptArray::TryAtFast(asUINT index, void *&outPtr) const
{
#if defined(__GNUC__) || defined(__clang__)
	if( __builtin_expect(buffer == 0 || index >= buffer->numElements, 0) )
		return false;
#else
	if( buffer == 0 || index >= buffer->numElements )
		return false;
#endif
	if( (subTypeId & asTYPEID_MASK_OBJECT) && !(subTypeId & asTYPEID_OBJHANDLE) )
		outPtr = *(void**)(buffer->data + elementSize*index);
	else
		outPtr = buffer->data + elementSize*index;
	return true;
}

inline void CScriptArray::AddRef() const
{
	// Clear the GC flag then increase the counter
	gcFlag = false;
	scriptArrayAtomicInc(refCount);
}

inline void CScriptArray::Release() const
{
	// Clearing the GC flag then descrease the counter
	gcFlag = false;
	if( scriptArrayAtomicDec(refCount) == 0 )
	{
		// When reaching 0 no more references to this instance
		// exists and the object should be destroyed
		DestroyOnLastRelease();
	}
}

inline bool CScriptArray::TryReleaseFast() const
{
#if !defined(AS_NO_THREADS) && !defined(AS_NO_ATOMIC)
	auto *a = reinterpret_cast<std::atomic<int>*>(&refCount);
	int cur = a->load(std::memory_order_relaxed);
	while( cur > 1 )
	{
		if( gcFlag ) gcFlag = false;
		// Starsector 定制：计数 > 1 时不销毁对象，只需 release，全平台启用并消除 ARM64 casal 全屏障。
		if( a->compare_exchange_weak(cur, cur - 1, std::memory_order_release, std::memory_order_relaxed) )
			return true;
	}
	return false;
#else
	if( refCount > 1 ) { if( gcFlag ) gcFlag = false; --refCount; return true; }
	return false;
#endif
}

void RegisterScriptArray(asIScriptEngine *engine, bool defaultArray);

END_AS_NAMESPACE

#endif
