#pragma once
#include "../SDK.hpp"
#include <chrono>
#include <cmath>

namespace brt::team_spot {
using namespace SDK;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
// 使用 UE 所属玩家控制器的可靠消息，参数是网络对象引用，不传坐标或名单。
inline constexpr int showBase = 0x42520000, clear = 0x42530000;
inline bool IsShow(int op) {return (static_cast<unsigned>(op)>>16)==0x4252;}
inline FName PositionTag() {static const auto tag=UKismetStringLibrary::Conv_StringToName(L"BrtPveTeamMarkPosition"); return tag;}
inline bool Valid(UObject* obj) { return obj && UKismetSystemLibrary::IsValid(obj); }
inline bool Pve(const std::string& n) { return n=="BP_PBGameMode_Rush_PVE_Easy_C" ||
    n=="BP_PBGameMode_Rush_PVE_Normal_C" || n=="BP_PBGameMode_Rush_PVE_Hard_C"; }
inline bool Living(APBCharacter* p) { return Valid(p) && p->IsAlive() && !p->IsInKilledStatus() && Valid(p->PBPlayerState); }
inline bool Team(APBPlayerState* a, APBPlayerState* b, ETeamAttitude attitude) {
    if (!Valid(a) || !Valid(b)) return false;
    const auto x=a->GetGenericTeamId(), y=b->GetGenericTeamId();
    return x.TeamID!=255 && y.TeamID!=255 && UPBGameplayStatics::GetAttitudeByGenericTeamID(x,y)==attitude;
}
struct Ref {
    TSoftObjectPtr<UObject> ptr{};
    Ref()=default;
    explicit Ref(UObject* p) : ptr(UKismetSystemLibrary::Conv_ObjectToSoftObjectReference(p)) {}
    template<class T> T* Get() const {
        if (ptr.WeakPtr.ObjectSerialNumber<=0) return nullptr;
        auto* p=UKismetSystemLibrary::Conv_SoftObjectReferenceToObject(ptr);
        if (!Valid(p)) return nullptr;
        const auto r=UKismetSystemLibrary::Conv_ObjectToSoftObjectReference(p);
        if (r.WeakPtr.ObjectIndex!=ptr.WeakPtr.ObjectIndex || r.WeakPtr.ObjectSerialNumber!=ptr.WeakPtr.ObjectSerialNumber ||
            !p->IsA(T::StaticClass())) return nullptr;
        return static_cast<T*>(p);
    }
};
}
