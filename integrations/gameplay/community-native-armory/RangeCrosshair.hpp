#pragma once

#include "ArmoryScope.hpp"
#include <cstring>

namespace brt::armory {
// CrossHair_C.Tick 直接用 Blueprint 的 OwnerPawn，不等同于窗口当前 Possess 的 Pawn。
inline APBCharacter* CrosshairPawn(UObject* widget) {
    if (!widget || !widget->IsA(UUserWidget::StaticClass()) || widget->IsDefaultObject()) return nullptr;
    for (const auto* field = widget->Class->ChildProperties; field; field = field->Next) {
        if (field->Name.ToString() != "OwnerPawn" || !field->ClassPrivate ||
            field->ClassPrivate->Name.ToString() != "ObjectProperty") continue;
        const auto* property = static_cast<const FObjectPropertyBase*>(field);
        if (property->ArrayDim != 1 || property->ElementSize != sizeof(UObject*) || !property->PropertyClass ||
            !property->PropertyClass->IsSubclassOf(APBCharacter::StaticClass()) ||
            property->Offset < sizeof(UUserWidget) ||
            property->Offset > widget->Class->Size - static_cast<int>(sizeof(UObject*))) return nullptr;
        UObject* pawn{};
        std::memcpy(&pawn, reinterpret_cast<const char*>(widget) + property->Offset, sizeof(pawn));
        return Valid(pawn) && pawn->IsA(APBCharacter::StaticClass()) ? static_cast<APBCharacter*>(pawn) : nullptr;
    }
    return nullptr;
}

inline bool CanUpdateCrosshair(APBCharacter* pawn) {
    if (!pawn || pawn->IsActorBeingDestroyed()) return false;
    auto* gun = pawn->GetCurrentWeapon();
    if (!Valid(gun) || gun->IsActorBeingDestroyed() || gun->MyPBCharacter != pawn) return false;
    using State = ECharacterStatus;
    struct Curves { State state; UCurveFloat* normal; UCurveFloat* aiming; };
    const auto& data = gun->WeaponConfigFromCSV;
    const Curves byState[] = {
        {State::Idle, data.Spread_NormalIdleCurve, data.Spread_TargettingIdleCurve},
        {State::SlowlyMoving, data.Spread_NormalSlowlyMovingCurve, data.Spread_TargettingSlowlyMovingCurve},
        {State::Running, data.Spread_NormalRunningCurve, data.Spread_TargettingRunningCurve},
        {State::Dash, data.Spread_NormalDashCurve, data.Spread_TargettingDashCurve},
        {State::Braking, data.Spread_NormalBrakingCurve, data.Spread_TargettingBrakingCurve},
        {State::Caught, data.Spread_NormalCaughtCurve, data.Spread_TargettingCaughtCurve},
    };
    const auto state = pawn->GetCurrentCharacterStatus();
    for (const auto& curves : byState) {
        // 两条曲线都必须有效；原版 getter 用武器自己的瞄准标志选择。
        if (curves.state != state || !Valid(curves.normal) || !Valid(curves.aiming)) continue;
        for (const auto& multiplier : pawn->TargetingStatusMap) {
            if (multiplier.Key() == state) return true;
        }
    }
    return false;
}

inline bool HoldCrosshair(UObject* object, std::string_view event) {
    if (event != "Function CrossHair.CrossHair_C.Tick" || !LocalLobby()) return false;
    const bool hold = !CanUpdateCrosshair(CrosshairPawn(object));
    static bool holding{};
    if (hold != holding) {
        holding = hold;
        Note("crosshair", "native", hold ? "waiting-for-weapon" : "ready");
    }
    return hold;
}
}
