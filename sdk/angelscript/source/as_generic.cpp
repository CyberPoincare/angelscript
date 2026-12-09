/*
   AngelCode Scripting Library
   Copyright (c) 2003-2025 Andreas Jonsson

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
// as_generic.cpp
//
// This class handles the call to a function registered with asCALL_GENERIC
//

#include "as_datatype.h"
#include "as_generic.h"
#include "as_scriptfunction.h"
#include "as_objecttype.h"
#include "as_scriptengine.h"

BEGIN_AS_NAMESPACE

// interface
void *asCGeneric::GetAuxiliary() const
{
	return sysFunction->GetAuxiliary();
}

// interface
asIScriptEngine *asCGeneric::GetEngine() const
{
	return (asIScriptEngine*)engine;
}

// interface
asIScriptFunction *asCGeneric::GetFunction() const
{
	return sysFunction;
}

// interface
void *asCGeneric::GetObject()
{
	return currentObject;
}

// interface
int asCGeneric::GetObjectTypeId() const
{
	asCDataType dt = asCDataType::CreateType(sysFunction->objectType, false);
	return engine->GetTypeIdFromDataType(dt);
}

// interface
int asCGeneric::GetArgCount() const
{
	return (int)sysFunction->parameterTypes.GetLength();
}

int asCGeneric::GetArgOffset(asUINT arg) const
{
	if( arg == 0 ) return 0;
	const asCArray<int> &offsets = sysFunction->sysFuncIntf->genericArgOffsets;
	if( arg < offsets.GetLength() ) return offsets[arg];
	// 宿主在引擎 Prepare 之前直接调用注册行为时，保留 SDK 的现场计算。
	int offset = 0;
	for( asUINT n = 0; n < arg; ++n )
		offset += sysFunction->parameterTypes[n].GetSizeOnStackDWords();
	return offset;
}

// interface
asBYTE asCGeneric::GetArgByte(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
	if( arg < intf->genericArgFixedTypeIds.GetLength() )
	{
		const int fixedId = intf->genericArgFixedTypeIds[arg];
		if( fixedId == asTYPEID_BOOL || fixedId == asTYPEID_INT8 || fixedId == asTYPEID_UINT8 )
		{
			if( !sysFunction->parameterTypes[arg].IsReference() )
				return *(asBYTE*)&stackPointer[arg == 0 ? 0 : intf->genericArgOffsets[arg]];
		}
	}

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 1 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(asBYTE*)&stackPointer[offset];
}

// interface
asWORD asCGeneric::GetArgWord(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 2 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(asWORD*)&stackPointer[offset];
}

// interface
asDWORD asCGeneric::GetArgDWord(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
	if( arg < intf->genericArgFixedTypeIds.GetLength() )
	{
		const int fixedId = intf->genericArgFixedTypeIds[arg];
		if( fixedId == asTYPEID_INT32 || fixedId == asTYPEID_UINT32 || fixedId == asTYPEID_FLOAT )
		{
			if( !sysFunction->parameterTypes[arg].IsReference() )
				return *(asDWORD*)&stackPointer[arg == 0 ? 0 : intf->genericArgOffsets[arg]];
		}
	}

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 4 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(asDWORD*)&stackPointer[offset];
}

// interface
asQWORD asCGeneric::GetArgQWord(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 8 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(asQWORD*)(&stackPointer[offset]);
}

// interface
float asCGeneric::GetArgFloat(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
	if( arg < intf->genericArgFixedTypeIds.GetLength() )
	{
		const int fixedId = intf->genericArgFixedTypeIds[arg];
		if( fixedId == asTYPEID_FLOAT || fixedId == asTYPEID_INT32 || fixedId == asTYPEID_UINT32 )
		{
			if( !sysFunction->parameterTypes[arg].IsReference() )
				return *(float*)(&stackPointer[arg == 0 ? 0 : intf->genericArgOffsets[arg]]);
		}
	}

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 4 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(float*)(&stackPointer[offset]);
}

// interface
double asCGeneric::GetArgDouble(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( (dt->IsObject() || dt->IsFuncdef()) || dt->IsReference() )
		return 0;

	if( dt->GetSizeInMemoryBytes() != 8 )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(double*)(&stackPointer[offset]);
}

// interface
void *asCGeneric::GetArgAddress(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
	if( arg < intf->genericArgInOutFlags.GetLength() && (intf->genericArgInOutFlags[arg] & asTM_INOUTREF) != 0 )
		return (void*)*(asPWORD*)(&stackPointer[arg == 0 ? 0 : intf->genericArgOffsets[arg]]);

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( !dt->IsReference() && !dt->IsObjectHandle() )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return (void*)*(asPWORD*)(&stackPointer[offset]);
}

// interface
void *asCGeneric::GetArgObject(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	// Verify that the type is correct
	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( !dt->IsObject() && !dt->IsFuncdef() )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// Get the value
	return *(void**)(&stackPointer[offset]);
}

// interface
void *asCGeneric::GetAddressOfArg(asUINT arg)
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	// Determine the position of the argument
	int offset = GetArgOffset(arg);

	// For object variables it's necessary to dereference the pointer to get the address of the value
	if( !sysFunction->parameterTypes[arg].IsReference() && 
		sysFunction->parameterTypes[arg].IsObject() && 
		!sysFunction->parameterTypes[arg].IsObjectHandle() )
		return *(void**)&stackPointer[offset];

	// Get the address of the value
	return &stackPointer[offset];
}

// interface
int asCGeneric::GetArgTypeId(asUINT arg, asDWORD *flags) const
{
	if( arg >= (unsigned)sysFunction->parameterTypes.GetLength() )
		return 0;

	if( flags )
	{
		const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
		if( arg < intf->genericArgInOutFlags.GetLength() )
			*flags = intf->genericArgInOutFlags[arg];
		else
		{
			*flags = sysFunction->inOutFlags[arg];
			*flags |= sysFunction->parameterTypes[arg].IsReadOnly() ? asTM_CONST : 0;
		}
	}

	const asSSystemFunctionInterface *intf = sysFunction->sysFuncIntf;
	asCArray<int> &fixedIds = sysFunction->sysFuncIntf->genericArgFixedTypeIds;
	if( arg < fixedIds.GetLength() )
	{
		const int fixedId = fixedIds[arg];
		if( fixedId >= 0 )
			return fixedId;
		if( fixedId == -1 )
			return stackPointer[(arg == 0 ? 0 : intf->genericArgOffsets[arg]) + AS_PTR_SIZE];
		const int resolved = engine->GetTypeIdFromDataType(sysFunction->parameterTypes[arg]);
		if( resolved >= 0 )
			fixedIds[arg] = resolved;
		return resolved;
	}

	asCDataType *dt = &sysFunction->parameterTypes[arg];
	if( dt->GetTokenType() != ttQuestion )
		return engine->GetTypeIdFromDataType(*dt);
	else
		return stackPointer[GetArgOffset(arg) + AS_PTR_SIZE];
}

// Starsector 定制：单次非虚直读 generic 参数地址、类型编号与修饰标志。
AS_API void asGetGenericArgFast(const asIScriptGeneric *gen, asUINT arg, void **outAddr, int *outTypeId, asDWORD *outFlags)
{
	if( !gen )
	{
		if( outAddr ) *outAddr = 0;
		if( outTypeId ) *outTypeId = 0;
		if( outFlags ) *outFlags = 0;
		return;
	}
	const auto *g = static_cast<const asCGeneric*>(gen);
	const asCScriptFunction *fn = g->sysFunction;
	if( arg >= (unsigned)fn->parameterTypes.GetLength() )
	{
		if( outAddr ) *outAddr = 0;
		if( outTypeId ) *outTypeId = 0;
		if( outFlags ) *outFlags = 0;
		return;
	}
	asSSystemFunctionInterface *intf = fn->sysFuncIntf;
	const int offset = (arg == 0)
		? 0
		: (arg < intf->genericArgOffsets.GetLength() ? intf->genericArgOffsets[arg] : g->GetArgOffset(arg));
	asDWORD flagsVal = 0;
	if( arg < intf->genericArgInOutFlags.GetLength() )
		flagsVal = intf->genericArgInOutFlags[arg];
	else
	{
		flagsVal = fn->inOutFlags[arg];
		flagsVal |= fn->parameterTypes[arg].IsReadOnly() ? asTM_CONST : 0;
	}
	if( outFlags ) *outFlags = flagsVal;
	if( outTypeId )
	{
		asCArray<int> &fixedIds = intf->genericArgFixedTypeIds;
		if( arg < fixedIds.GetLength() )
		{
			const int fixedId = fixedIds[arg];
			if( fixedId >= 0 )
				*outTypeId = fixedId;
			else if( fixedId == -1 )
				*outTypeId = (int)g->stackPointer[offset + AS_PTR_SIZE];
			else
			{
				const int resolved = g->engine->GetTypeIdFromDataType(fn->parameterTypes[arg]);
				if( resolved >= 0 ) fixedIds[arg] = resolved;
				*outTypeId = resolved;
			}
		}
		else
		{
			const asCDataType &dt = fn->parameterTypes[arg];
			*outTypeId = (dt.GetTokenType() != ttQuestion)
				? g->engine->GetTypeIdFromDataType(dt)
				: (int)g->stackPointer[offset + AS_PTR_SIZE];
		}
	}
	if( outAddr )
	{
		if( (flagsVal & asTM_INOUTREF) != 0 )
			*outAddr = (void*)*(asPWORD*)(&g->stackPointer[offset]);
		else
		{
			const asCDataType &dt = fn->parameterTypes[arg];
			if( !dt.IsReference() && dt.IsObject() && !dt.IsObjectHandle() )
				*outAddr = *(void**)&g->stackPointer[offset];
			else
				*outAddr = (void*)&g->stackPointer[offset];
		}
	}
}

// interface
int asCGeneric::SetReturnByte(asBYTE val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttBool || tok == ttInt8 || tok == ttUInt8 )
		{
			*(asBYTE*)&returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeInMemoryBytes() != 1 )
		return asINVALID_TYPE;
	*(asBYTE*)&returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnWord(asWORD val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttInt16 || tok == ttUInt16 )
		{
			*(asWORD*)&returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeInMemoryBytes() != 2 )
		return asINVALID_TYPE;
	*(asWORD*)&returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnDWord(asDWORD val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttInt || tok == ttUInt || tok == ttFloat )
		{
			*(asDWORD*)&returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeInMemoryBytes() != 4 )
		return asINVALID_TYPE;
	*(asDWORD*)&returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnQWord(asQWORD val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttInt64 || tok == ttUInt64 || tok == ttDouble )
		{
			returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeOnStackDWords() != 2 )
		return asINVALID_TYPE;
	returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnFloat(float val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttFloat || tok == ttInt || tok == ttUInt )
		{
			*(float*)&returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeOnStackDWords() != 1 )
		return asINVALID_TYPE;
	*(float*)&returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnDouble(double val)
{
	const asCDataType &rt = sysFunction->returnType;
	if( !rt.IsObject() && !rt.IsFuncdef() && !rt.IsReference() )
	{
		const eTokenType tok = rt.GetTokenType();
		if( tok == ttDouble || tok == ttInt64 || tok == ttUInt64 )
		{
			*(double*)&returnVal = val;
			return 0;
		}
	}
	if( (rt.IsObject() || rt.IsFuncdef()) || rt.IsReference() )
		return asINVALID_TYPE;
	if( rt.GetSizeOnStackDWords() != 2 )
		return asINVALID_TYPE;
	*(double*)&returnVal = val;
	return 0;
}

// interface
int asCGeneric::SetReturnAddress(void *val)
{
	// Verify the type of the return value
	if( sysFunction->returnType.IsReference() )
	{
		// Store the value
		*(void**)&returnVal = val;
		return 0;
	}
	else if( sysFunction->returnType.IsObjectHandle() )
	{
		// Store the handle without increasing reference
		objectRegister = engine->ResolveObjectReference(val, sysFunction->returnType.GetTypeInfo());
		// 载体返回是原生拥有者的借出；@+ 的增持留给调用方统一执行。
		if( objectRegister != val && !sysFunction->sysFuncIntf->returnAutoHandle )
			engine->AddRefScriptObject(objectRegister, sysFunction->returnType.GetTypeInfo());
		return 0;
	}

	return asINVALID_TYPE;
}

// interface
int asCGeneric::SetReturnObject(void *obj)
{
	asCDataType *dt = &sysFunction->returnType;
	if( !dt->IsObject() && !dt->IsFuncdef() )
		return asINVALID_TYPE;

	if( dt->IsReference() )
	{
		*(void**)&returnVal = obj;
		return 0;
	}

	if( dt->IsObjectHandle() )
	{
		obj = engine->ResolveObjectReference(obj, dt->GetTypeInfo());
		// Increase the reference counter
		if (dt->IsFuncdef())
		{
			if (obj)
				reinterpret_cast<asIScriptFunction*>(obj)->AddRef();
		}
		else
		{
			asSTypeBehaviour *beh = &CastToObjectType(dt->GetTypeInfo())->beh;
			if (obj && beh && beh->addref)
			{
				if (beh->fastAddRef)
					beh->fastAddRef(obj);
				else
					engine->CallObjectMethod(obj, beh->addref);
			}
		}
	}
	else
	{
		// If function returns object by value the memory is already allocated.
		// Here we should just initialize that memory by calling the copy constructor
		// or the default constructor followed by the assignment operator
		void *mem = (void*)*(asPWORD*)&stackPointer[-AS_PTR_SIZE];
		engine->ConstructScriptObjectCopy(mem, obj, CastToObjectType(dt->GetTypeInfo()));
		return 0;
	}

	objectRegister = obj;

	return 0;
}

// internal
void *asCGeneric::GetReturnPointer()
{
	asCDataType &dt = sysFunction->returnType;

	if( (dt.IsObject() ||dt.IsFuncdef()) && !dt.IsReference() )
	{
		// This function doesn't support returning on the stack but the use of 
		// the function doesn't require it so we don't need to implement it here.
		asASSERT( !sysFunction->DoesReturnOnStack() );

		return &objectRegister;
	}

	return &returnVal;
}

// interface
void *asCGeneric::GetAddressOfReturnLocation()
{
	asCDataType &dt = sysFunction->returnType;

	if( (dt.IsObject() || dt.IsFuncdef()) && !dt.IsReference() )
	{
		if( sysFunction->DoesReturnOnStack() )
		{
			// The memory is already preallocated on the stack,
			// and the pointer to the location is found before the first arg
			return (void*)*(asPWORD*)&stackPointer[-AS_PTR_SIZE];
		}

		// Reference types store the handle in the objectReference
		return &objectRegister;
	}

	// Primitive types and references are stored in the returnVal property
	return &returnVal;
}

// interface
int asCGeneric::GetReturnTypeId(asDWORD *flags) const
{
	return sysFunction->GetReturnTypeId(flags);
}

asCGenericVariadic::asCGenericVariadic(asCScriptEngine* engine, asCScriptFunction* sysFunction, void* currentObject, asDWORD* stackPointer, asDWORD stackArgCount)
	: asCGeneric(engine, sysFunction, currentObject, stackPointer), argCount(stackArgCount)
{
}

int asCGenericVariadic::GetArgCount() const
{
	return argCount;
}

int asCGenericVariadic::GetArgTypeId(asUINT arg, asDWORD* flags) const
{
	asUINT idx = arg;
	if (idx >= sysFunction->parameterTypes.GetLength() - 1)
		idx = sysFunction->parameterTypes.GetLength() - 1;

	if (flags)
	{
		*flags = sysFunction->inOutFlags[idx];
		*flags |= sysFunction->parameterTypes[idx].IsReadOnly() ? asTM_CONST : 0;
	}

	asCDataType* dt = GetArgDataType(idx);
    if (dt->GetTokenType() != ttQuestion)
		return engine->GetTypeIdFromDataType(*dt);
	else
	{
		int offset = GetArgOffsetOnStack(arg); // Use "arg" here to iterate all arguments

		// Skip the actual value to get to the type id
		offset += AS_PTR_SIZE;

		// Get the value
		return stackPointer[offset];
	}
}

asBYTE asCGenericVariadic::GetArgByte(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 1)
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(asBYTE*)&stackPointer[offset];
}

asWORD asCGenericVariadic::GetArgWord(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 2)
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(asWORD*)&stackPointer[offset];
}

asDWORD asCGenericVariadic::GetArgDWord(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 4)
        return 0;

    int offset = GetArgOffsetOnStack(arg);
    // Get the value
    return *(asDWORD*)&stackPointer[offset];
}

asQWORD asCGenericVariadic::GetArgQWord(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 8)
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(asQWORD*)&stackPointer[offset];
}

float asCGenericVariadic::GetArgFloat(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 4)
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(float*)&stackPointer[offset];
}

double asCGenericVariadic::GetArgDouble(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if ((dt->IsObject() || dt->IsFuncdef()) || dt->IsReference())
		return 0;

	if (dt->GetSizeInMemoryBytes() != 8)
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(double*)&stackPointer[offset];
}

void* asCGenericVariadic::GetArgAddress(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if (!dt->IsReference() && !dt->IsObjectHandle())
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return (void*)*(asPWORD*)&stackPointer[offset];
}

void* asCGenericVariadic::GetArgObject(asUINT arg)
{
	// Verify that the type is correct
	asCDataType* dt = GetArgDataType(arg);
	if (!dt->IsObject() && !dt->IsFuncdef())
		return 0;

	int offset = GetArgOffsetOnStack(arg);
	// Get the value
	return *(void**)(&stackPointer[offset]);
}

void* asCGenericVariadic::GetAddressOfArg(asUINT arg)
{
	// Determine the position of the argument
	int offset = GetArgOffsetOnStack(arg);

	// For object variables it's necessary to dereference the pointer to get the address of the value
	if (!sysFunction->parameterTypes[arg].IsReference() &&
		sysFunction->parameterTypes[arg].IsObject() &&
		!sysFunction->parameterTypes[arg].IsObjectHandle())
		return *(void**)&stackPointer[offset];

	// Get the address of the value
	return &stackPointer[offset];
}

void* asCGenericVariadic::GetAddressOfReturnLocation()
{
	asCDataType& dt = sysFunction->returnType;

	if ((dt.IsObject() || dt.IsFuncdef()) && !dt.IsReference())
	{
		if (sysFunction->DoesReturnOnStack())
		{
			// The memory is already preallocated on the stack,
			// and the pointer to the location is found before the first arg
			return (void*)*(asPWORD*)&stackPointer[-(AS_PTR_SIZE + 1)];
		}

		// Reference types store the handle in the objectReference
		return &objectRegister;
	}

	// Primitive types and references are stored in the returnVal property
	return &returnVal;
}

int asCGenericVariadic::SetReturnObject(void* obj)
{
	asCDataType* dt = &sysFunction->returnType;
	if (!dt->IsObject() && !dt->IsFuncdef())
		return asINVALID_TYPE;

	if (dt->IsReference())
	{
		*(void**)&returnVal = obj;
		return 0;
	}

	if (dt->IsObjectHandle())
	{
		obj = engine->ResolveObjectReference(obj, dt->GetTypeInfo());
		// Increase the reference counter
		if (dt->IsFuncdef())
		{
			if (obj)
				reinterpret_cast<asIScriptFunction*>(obj)->AddRef();
		}
		else
		{
			asSTypeBehaviour* beh = &CastToObjectType(dt->GetTypeInfo())->beh;
			if (obj && beh && beh->addref)
				engine->CallObjectMethod(obj, beh->addref);
		}
	}
	else
	{
		// If function returns object by value the memory is already allocated.
		// Here we should just initialize that memory by calling the copy constructor
		// or the default constructor followed by the assignment operator
		void* mem = (void*)*(asPWORD*)&stackPointer[-(AS_PTR_SIZE + 1)];
		engine->ConstructScriptObjectCopy(mem, obj, CastToObjectType(dt->GetTypeInfo()));
		return 0;
	}

	objectRegister = obj;

	return 0;
}

asCDataType* asCGenericVariadic::GetArgDataType(asUINT arg) const
{
	if (arg >= sysFunction->parameterTypes.GetLength() - 1)
		arg = sysFunction->parameterTypes.GetLength() - 1;

	return &sysFunction->parameterTypes[arg];
}

int asCGenericVariadic::GetArgOffsetOnStack(asUINT arg) const
{
	// Determine the position of the argument
	int offset = 0;
	for (asUINT n = 0; n < arg; n++)
	{
		if (n >= sysFunction->parameterTypes.GetLength() - 1)
		{
			asUINT idx = sysFunction->parameterTypes.GetLength() - 1;
			offset += sysFunction->parameterTypes[idx].GetSizeOnStackDWords();
		}
		else
			offset += sysFunction->parameterTypes[n].GetSizeOnStackDWords();
	}

	return offset;
}

END_AS_NAMESPACE
