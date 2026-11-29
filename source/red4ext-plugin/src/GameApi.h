#pragma once

// Small helpers around REDengine RTTI system calls. All calls are made on the
// game's main thread, from the Running-state OnUpdate callback.

#include <RED4ext/RED4ext.hpp>

namespace cp2077_blood {

RED4ext::CClass*       FindClass(const char* aName);
RED4ext::CBaseFunction* FindFunction(const char* aClass, const char* aFunc);
bool                   CallSystem(const char* aClass, const char* aFunc,
                                  void* aOut, RED4ext::StackArgs_t& aArgs);
bool                   CallSystem(RED4ext::CClass* aClass, RED4ext::CBaseFunction* aFunc,
                                  void* aOut, RED4ext::StackArgs_t& aArgs);

} // namespace cp2077_blood
