#ifndef SCRIPTDICTIONARY_H
#define SCRIPTDICTIONARY_H

// The dictionary class relies on the script string object, thus the script
// string type must be registered with the engine before registering the
// dictionary type

#ifndef ANGELSCRIPT_H
// Avoid having to inform include path if header is already include before
#include <angelscript.h>
#endif

// By default the CScriptDictionary use the std::string for the keys.
// If the application uses a custom string type, then this typedef
// can be changed accordingly.
#include <string>
typedef std::string dictKey_t;

// Forward declare CScriptDictValue so we can typedef the internal map type
BEGIN_AS_NAMESPACE
class CScriptDictValue;
END_AS_NAMESPACE

// C++11 introduced the std::unordered_map which is a hash map which is
// is generally more performatic for lookups than the std::map which is a
// binary tree.
// TODO: memory: The map allocator should use the asAllocMem and asFreeMem
#if AS_CAN_USE_CPP11
#include <unordered_map>
#include <memory>
#include <utility>
typedef std::unordered_map<dictKey_t, AS_NAMESPACE_QUALIFIER CScriptDictValue> dictMap_t;
#else
#include <map>
typedef std::map<dictKey_t, AS_NAMESPACE_QUALIFIER CScriptDictValue> dictMap_t;
#endif


#ifdef _MSC_VER
// Turn off annoying warnings about truncated symbol names
#pragma warning (disable:4786)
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


BEGIN_AS_NAMESPACE

class CScriptArray;
class CScriptDictionary;

class CScriptDictValue
{
public:
	CScriptDictValue() : m_valueObj(0), m_engine(0), m_typeId(0) {};
	CScriptDictValue(asIScriptEngine* engine) : m_valueObj(0), m_engine(engine), m_typeId(0) {};
	CScriptDictValue(asIScriptEngine *engine, void *value, int typeId);
	CScriptDictValue(const CScriptDictValue &other);
#if AS_CAN_USE_CPP11
	CScriptDictValue(CScriptDictValue &&other) noexcept;
#endif

	// Java 宿主已经装箱的不可变 String；AS 取回 string 值时仍独立复制。
	struct JavaStringStorage {
		virtual ~JavaStringStorage() = default;
		virtual const std::string& GetString() const = 0;
		virtual void* GetInlineIdentity() const { return objectIdentity.get(); }
		std::shared_ptr<void> objectIdentity;
	};
	CScriptDictValue(asIScriptEngine *engine, int stringTypeId, std::shared_ptr<JavaStringStorage> storage);
	bool HasJavaStringStorage() const noexcept { return m_sharedJavaString && m_objectIdentity != nullptr; }
	const std::string* BorrowJavaString() const noexcept {
		return m_sharedJavaString ? static_cast<const std::string*>(m_valueObj) : nullptr;
	}
	std::shared_ptr<JavaStringStorage> GetJavaStringStorage() const {
		return m_sharedJavaString ? std::static_pointer_cast<JavaStringStorage>(m_objectIdentity) : nullptr;
	}

	// Destructor must not be called without first calling FreeValue, otherwise a memory leak will occur
	~CScriptDictValue();
	CScriptDictValue &operator=(const CScriptDictValue &other);
#if AS_CAN_USE_CPP11
	CScriptDictValue &operator=(CScriptDictValue &&other) noexcept;
#endif

	// Replace the stored value
	void Set(void *value, int typeId);
	void Set(const asINT64 &value);
	void Set(const double &value);
	void Set(CScriptDictValue &value);

	// Gets the stored value. Returns false if the value isn't compatible with the informed typeId
	bool Get(void *value, int typeId) const;
	bool Get(asINT64 &value) const;
	bool Get(double &value) const;

	// Returns the address of the stored value for inspection
	const void *GetAddressOfValue() const;

	// Returns the type id of the stored value
	int  GetTypeId() const { return m_typeId; }
	// Starsector 定制：供原生字节码直联的内联快路径；仅处理无脚本回调、无异常的空/不可变字符串/原始标量情形。
	bool IsEmptyFast() const noexcept { return m_typeId == 0 && m_objectIdentity == nullptr; }
	bool IsPureJavaStringFast() const noexcept { return m_sharedJavaString; }
	bool IsNullFast() const noexcept {
		return m_typeId == 0 || ((m_typeId & asTYPEID_OBJHANDLE) != 0 && m_valueObj == nullptr);
	}
	bool TryDestructFast() noexcept {
		if (m_typeId == 0 && m_objectIdentity == nullptr) return true;
		if (m_sharedJavaString) {
			m_valueObj = nullptr;
			m_typeId = 0;
			m_sharedJavaString = false;
			m_objectIdentity.reset();
			return true;
		}
		if (m_typeId > 0 && m_typeId <= asTYPEID_DOUBLE) {
			m_valueInt = 0;
			m_typeId = 0;
			m_objectIdentity.reset();
			return true;
		}
		return false;
	}
	bool TryCopyAssignFast(const CScriptDictValue& src, asIScriptEngine* engine, int stringTypeId) noexcept {
		if (this == &src) return true;
		if (src.m_typeId == 0) {
			if (m_typeId == 0 && m_objectIdentity == nullptr) return true;
			if (TryDestructFast()) {
				if (m_engine == nullptr) m_engine = src.m_engine != nullptr ? src.m_engine : engine;
				return true;
			}
			return false;
		}
		if (src.m_sharedJavaString && src.m_engine == engine && src.m_typeId == stringTypeId &&
		    (m_engine == nullptr || m_engine == engine) &&
		    TryDestructFast()) {
			m_valueObj = src.m_valueObj;
			m_engine = engine;
			m_typeId = stringTypeId;
			m_borrowedObjectHandle = false;
			m_sharedJavaString = true;
			m_objectIdentity = src.m_objectIdentity;
			return true;
		}
		return false;
	}
	// Starsector：原生共享拥有者枚举值时使用它实际所属引擎的类型表。
	asIScriptEngine *GetEngine() const { return m_engine; }

	// Starsector：Java Object 的不可变句柄载体可共享存储，但每条外部引用仍分别
	// 持有实际对象。转交当前这一条引用后，载体只借读；普通复制仍取得独立引用。
	void DetachObjectHandleOwnership();

	// 项目定制：宿主将基本值承接为 Java 包装对象时，复制字典值仍保留同一对象身份。
	// 此元数据不持有 AS 对象；游戏字段和装箱规则由宿主实现。
	bool HasObjectIdentity() const noexcept { return m_objectIdentity != nullptr; }
	const void* GetObjectIdentityAddress() const noexcept {
		return m_sharedJavaString
			? static_cast<const JavaStringStorage*>(m_objectIdentity.get())->GetInlineIdentity()
			: m_objectIdentity.get();
	}
	std::shared_ptr<void> GetObjectIdentity() const {
		if (!m_sharedJavaString) return m_objectIdentity;
		const auto* storage = static_cast<const JavaStringStorage*>(m_objectIdentity.get());
		if (storage->objectIdentity) return storage->objectIdentity;
		if (void* inlineId = storage->GetInlineIdentity()) return std::shared_ptr<void>(m_objectIdentity, inlineId);
		return {};
	}
	void SetObjectIdentity(std::shared_ptr<void> identity) const;

	// Free the stored value
	void FreeValue();

	// GC callback
	void ReleaseReferences(asIScriptEngine* engine);
	void EnumReferences(asIScriptEngine *engine);

protected:
	friend class CScriptDictionary;

	union
	{
		asINT64 m_valueInt;
		double  m_valueFlt;
		mutable void *m_valueObj;
	};
	asIScriptEngine* m_engine;
	int m_typeId;
	bool m_borrowedObjectHandle = false;
	mutable bool m_sharedJavaString = false;
	mutable std::shared_ptr<void> m_objectIdentity;
};

class CScriptDictionary
{
public:
	// Factory functions
	static CScriptDictionary *Create(asIScriptEngine *engine);

	// Called from the script to instantiate a dictionary from an initialization list
	static CScriptDictionary *Create(asBYTE *buffer);

	// Reference counting
	void AddRef() const;
	void Release() const;

	// Reassign the dictionary
	CScriptDictionary &operator =(const CScriptDictionary &other);

	// Sets a key/value pair
	void Set(const dictKey_t &key, void *value, int typeId);
	void Set(const dictKey_t &key, const asINT64 &value);
	void Set(const dictKey_t &key, const double &value);

	// Gets the stored value. Returns false if the value isn't compatible with the informed typeId
	bool Get(const dictKey_t &key, void *value, int typeId) const;
	bool Get(const dictKey_t &key, asINT64 &value) const;
	bool Get(const dictKey_t &key, double &value) const;

	// Index accessors. If the dictionary is not const it inserts the value if it doesn't already exist
	// If the dictionary is const then a script exception is set if it doesn't exist and a null pointer is returned
	CScriptDictValue *operator[](const dictKey_t &key);
	const CScriptDictValue *operator[](const dictKey_t &key) const;

	// Returns the type id of the stored value, or negative if it doesn't exist
	int GetTypeId(const dictKey_t &key) const;

	// Returns true if the key is set
	bool Exists(const dictKey_t &key) const;

	// Returns true if there are no key/value pairs in the dictionary
	bool IsEmpty() const;

	// Returns the number of key/value pairs in the dictionary
	asUINT GetSize() const;

	// Deletes the key
	bool Delete(const dictKey_t &key);

	// Deletes all keys
	void DeleteAll();

	// 项目定制：跨 VM 共享 customData 字典时，查询字典所属引擎并在某 VM 关闭时释放仅属该 VM 的值槽。
	asIScriptEngine *GetEngine() const { return engine; }
	void ReleaseValuesForEngine(asIScriptEngine *targetEngine);

	// Get an array of all keys
	CScriptArray *GetKeys() const;

	// STL style iterator
	class CIterator
	{
	public:
		void operator++();    // Pre-increment
		void operator++(int); // Post-increment

		// This is needed to support C++11 range-for
		CIterator &operator*();

		bool operator==(const CIterator &other) const;
		bool operator!=(const CIterator &other) const;

		// Accessors
		const dictKey_t &GetKey() const;
		int              GetTypeId() const;
		bool             GetValue(asINT64 &value) const;
		bool             GetValue(double &value) const;
		bool             GetValue(void *value, int typeId) const;
		const void *     GetAddressOfValue() const;

	protected:
		friend class CScriptDictionary;

		CIterator();
		CIterator(const CScriptDictionary &dict,
		          dictMap_t::const_iterator it);

		CIterator &operator=(const CIterator &) {return *this;} // Not used

		dictMap_t::const_iterator m_it;
		const CScriptDictionary &m_dict;
	};

	CIterator begin() const;
	CIterator end() const;
	CIterator find(const dictKey_t &key) const;

	// Iterator to support foreach in script
	class CScriptDictIter
	{
	public: 
		// Reference counting
		void AddRef() const;
		void Release() const;

	protected:
		friend class CScriptDictionary;

		CIterator iter;
		mutable int refCount;
		asUINT iterGuard;

		CScriptDictIter(const CScriptDictionary* dict);
		~CScriptDictIter();
	};

	CScriptDictIter* opForBegin() const;
	bool opForEnd(const CScriptDictIter &iter) const;
	CScriptDictIter* opForNext(CScriptDictIter& iter) const;
	const CScriptDictValue& opForValue0(const CScriptDictIter& iter) const;
	const dictKey_t& opForValue1(const CScriptDictIter& iter) const;

	// Garbage collections behaviours
	int GetRefCount();
	void SetGCFlag();
	bool GetGCFlag();
	void EnumReferences(asIScriptEngine *engine);
	void ReleaseAllReferences(asIScriptEngine *engine);

protected:
	// Since the dictionary uses the asAllocMem and asFreeMem functions to allocate memory
	// the constructors are made protected so that the application cannot allocate it
	// manually in a different way
	CScriptDictionary(asIScriptEngine *engine);
	CScriptDictionary(asBYTE *buffer);

	// We don't want anyone to call the destructor directly, it should be called through the Release method
	virtual ~CScriptDictionary();

	// Cache the object types needed
	void Init(asIScriptEngine *engine);

	// Our properties
	asIScriptEngine *engine;
	mutable int      refCount;
	mutable bool     gcFlag;
	dictMap_t        dict;
	asUINT           iterGuard;
};

// This function will determine the configuration of the engine
// and use one of the two functions below to register the dictionary object
// Starsector：Java Object 宿主可自行注册赋值，保持装箱类型和引用身份。
// 默认仍保留 SDK 的赋值和数值提升，供普通 dictionary 用户使用。
void RegisterScriptDictionary(asIScriptEngine *engine, bool registerValueAssignment = true);

// Call this function to register the math functions
// using native calling conventions
void RegisterScriptDictionary_Native(asIScriptEngine *engine, bool registerValueAssignment = true);

// Use this one instead if native calling conventions
// are not supported on the target platform
void RegisterScriptDictionary_Generic(asIScriptEngine *engine, bool registerValueAssignment = true);

// Starsector 定制：供原生字节码指令证明按精确函数地址识别 dictionaryValue 构造/析构。
void CScriptDictValue_ConstructDirect(CScriptDictValue *self);
void CScriptDictValue_Destruct(CScriptDictValue *obj);

END_AS_NAMESPACE

#endif
