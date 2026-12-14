#pragma once

#include "NewItemQuery.hpp"
#include "NativePostMatchClient.hpp"
#include "../Hooking/HookCore.h"
#include <algorithm>
#include <optional>
#include <span>

namespace brt::local_settlement {

using namespace SDK;

inline SafetyHookInline originalSlotQuery;
inline thread_local bool queryingSlots = false;

// Resolve through Unreal so a table unloaded during travel cannot be mistaken
// for another object that reused its index. Never load assets on hover.
inline UDataTable* LoadedTable(const TSoftObjectPtr<UCompositeDataTable>& reference, const char* type) {
    TSoftObjectPtr<UObject> asset;
    static_cast<FSoftObjectPtr&>(asset) = reference;
    auto* object = UKismetSystemLibrary::Conv_SoftObjectReferenceToObject(asset);
    if (!object || !object->IsA(UDataTable::StaticClass())) return nullptr;
    auto* table = static_cast<UDataTable*>(object);
    return table->RowStruct && table->RowStruct->GetName() == type ? table : nullptr;
}

template<class Row>
const Row* FindDefinition(UDataTable* table, const FName& id) {
    const auto key = UPBDataTableFunctionLibrary::GetItemRedirectionID(id);
    for (const auto& row : table->RowMap)
        if (row.Key() == key) return reinterpret_cast<const Row*>(row.Value());
    return nullptr;
}

inline std::optional<bool> HasNewInSlots(UPBCustomizeManager* manager, const FName& id) {
    auto* world = UWorld::GetWorld();
    auto* instance = world ? world->OwningGameInstance : nullptr;
    if (!instance || !Lobby(*world) || !instance->LocalPlayers.IsValidIndex(0) ||
        manager->Outer != instance->LocalPlayers[0])
        return std::nullopt;

    auto* armory = static_cast<UPBArmoryManager*>(
        USubsystemBlueprintLibrary::GetGameInstanceSubsystem(world, UPBArmoryManager::StaticClass()));
    if (!armory) return std::nullopt;
    const auto& items = armory->Armorys.OwnedItems;
    if (!items.IsValid()) return std::nullopt;
    const std::span<const FPBItem> inventory(&items[0], items.Num());
    // Clearing the final dot refreshes every parent even with no new items left.
    if (std::none_of(inventory.begin(), inventory.end(), [](const auto& item) { return item.bIsNew; })) return false;

    auto* tables = static_cast<UPBDataTableManager*>(
        USubsystemBlueprintLibrary::GetEngineSubsystem(UPBDataTableManager::StaticClass()));
    if (!tables) return std::nullopt;
    auto* definitions = LoadedTable(tables->WeaponDefinitionDataTable, "PBWeaponDefinitionRow");
    auto* suites = LoadedTable(tables->WeaponSuitDefinitionDataTable, "PBWeaponSuiteDefinitionRow");
    if (!definitions || !suites) return std::nullopt;
    const auto* row = FindDefinition<FPBWeaponDefinitionRow>(definitions, id);
    if (!row) return std::nullopt;

    // Build 14530908 checks these ten slots. The same suite paintings and
    // ornaments apply to every slot, so include each group only once.
    const auto& scope = row->CustomScope;
    NewItemQuery query;
    for (const auto* ids : {&scope.MuzzleScope, &scope.BarrelScope, &scope.HandGuardScope,
            &scope.ReceiverUpperScope, &scope.GripScope, &scope.SightOpticalScope,
            &scope.PointerScope, &scope.SightIronScope, &scope.AmmoStorageDeviceScope,
            &scope.StockScope, &scope.OrnamentScope})
        query.Add(*ids);
    for (const auto& suit : scope.SuitScope) {
        if (suit == FName{}) continue;
        const auto* entry = FindDefinition<FPBWeaponSuiteDefinitionRow>(suites, suit);
        if (!entry) return std::nullopt;
        query.Add(entry->WeaponSuitPaintingIDArray);
    }
    return query.AnyNew(inventory);
}

inline bool QuerySlots(UPBCustomizeManager* manager, const FName* id, bool onGameThread) {
    if (onGameThread && !queryingSlots && manager && id) {
        struct Scope {
            Scope() { queryingSlots = true; }
            ~Scope() { queryingSlots = false; }
        } scope;
        try {
            if (auto result = HasNewInSlots(manager, *id)) return *result;
        } catch (const std::exception&) {
            // Fall back to the game's own query if the temporary index cannot be built.
        }
    }
    return originalSlotQuery.call<bool>(manager, id);
}

} // namespace brt::local_settlement
