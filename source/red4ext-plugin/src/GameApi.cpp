#include "GameApi.h"

#include <RED4ext/Scripting/Utils.hpp>

namespace cp2077_blood {

RED4ext::CClass* FindClass(const char* aName) {
    auto* rtti = RED4ext::CRTTISystem::Get();
    return rtti ? rtti->GetClass(RED4ext::CName(aName)) : nullptr;
}

RED4ext::CBaseFunction* FindFunction(const char* aClass, const char* aFunc) {
    auto* cls = FindClass(aClass);
    return cls ? cls->GetFunction(RED4ext::CName(aFunc)) : nullptr;
}

bool CallSystem(RED4ext::CClass* aClass, RED4ext::CBaseFunction* aFunc,
                void* aOut, RED4ext::StackArgs_t& aArgs) {
    if (!aClass || !aFunc) {
        return false;
    }
    return RED4ext::ExecuteFunction(aClass, aFunc, aOut, aArgs);
}

bool CallSystem(const char* aClass, const char* aFunc,
                void* aOut, RED4ext::StackArgs_t& aArgs) {
    return CallSystem(FindClass(aClass), FindFunction(aClass, aFunc), aOut, aArgs);
}

} // namespace cp2077_blood
