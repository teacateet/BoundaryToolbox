#pragma once

#include "../SDK/ProjectBoundary_classes.hpp"
#include <Windows.h>
#include <shellapi.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <string_view>

#pragma comment(lib, "shell32.lib")

namespace brt::armory {
using namespace SDK;
using Slot = EPBCharacterSlotType;
using Type = EPBWeaponSubType;
struct Entry { const wchar_t* role; Slot slot; const wchar_t* id; const wchar_t* definition; Type subtype; };
inline constexpr std::array entries{
    Entry{L"PEACE", Slot::SecondWeapon, L"PEACE_RU-TP82", L"RU-TP82", Type::HG},
    Entry{L"SNIPER", Slot::FirstWeapon, L"SNIPER_RU-PTRD", L"RU-PTRD", Type::SR},
    Entry{L"SNIPER", Slot::SecondWeapon, L"SNIPER_RU-TP82", L"RU-TP82", Type::HG},
};

inline FName Name(const wchar_t* id) { return UKismetStringLibrary::Conv_StringToName(id); }
inline bool Valid(UObject* object) { return object && UKismetSystemLibrary::IsValid(object); }

inline void Note(const char* event, std::string_view item, const char* result) noexcept {
    try {
        static unsigned lines{};
        if (lines >= 96) return;
        ++lines;
        static std::ofstream log = [] {
            wchar_t local[32768]{};
            const auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)));
            if (!n || n >= std::size(local)) return std::ofstream{};
            auto folder = std::filesystem::path(local) / L"ProjectBoundary/Saved/Logs";
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            return std::ofstream(folder / ("BRT-armory-" + std::to_string(GetCurrentProcessId()) + ".log"), std::ios::app);
        }();
        if (log.is_open()) {
            log << "[BRT-ARMORY] " << event << " item=" << item << " result=" << result << '\n';
            log.flush();
        }
    } catch (...) {}
}

template<class T>
inline T* Row(UDataTable* table, std::string_view kind, FName id) {
    if (!table || !table->RowStruct || table->RowStruct->GetName() != kind) return nullptr;
    for (const auto& row : table->RowMap) if (row.Key() == id) return reinterpret_cast<T*>(row.Value());
    return nullptr;
}

inline bool Contains(const TArray<FName>& list, FName id) {
    for (const auto& value : list) if (value == id) return true;
    return false;
}

// 先确认所有原版定义和重定向，再只追加这三个条目。沿用引擎 TArray 分配器。
inline bool Extend() {
    auto* manager = static_cast<UPBDataTableManager*>(
        USubsystemBlueprintLibrary::GetEngineSubsystem(UPBDataTableManager::StaticClass()));
    if (!manager) return false;
    auto* roles = manager->CharacterDefinitionDataTable.Get();
    auto* weapons = manager->WeaponDefinitionDataTable.Get();
    auto* redirects = manager->WeaponRedirectionDataTable.Get();
    if (!roles || !weapons || !redirects) return false;
    std::array<TArray<FName>*, entries.size()> scopes{};
    std::array<FName, entries.size()> itemIds{};
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        const auto id = Name(entry.id), base = Name(entry.definition);
        auto* role = Row<FPBCharacterDefinitionRow>(roles, "PBCharacterDefinitionRow", Name(entry.role));
        auto* redirection = Row<FPBWeaponDefinitionRedirectionRow>(redirects, "PBWeaponDefinitionRedirectionRow", id);
        auto* weapon = Row<FPBWeaponDefinitionRow>(weapons, "PBWeaponDefinitionRow", base);
        if (!role || role->bIsBot || !redirection || redirection->WeaponDefinitionID != base ||
            !weapon || weapon->Description.SubType != entry.subtype) return false;
        auto& scope = role->CustomScope.WeaponScope;
        if (!scope.IsValidIndex(0) || scope.Num() > 64) return false;
        scopes[i] = &scope;
        itemIds[i] = id;
    }
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (!Contains(*scopes[i], itemIds[i])) scopes[i]->Add(itemIds[i]);
    return true;
}

inline bool LocalLobby() {
    static const bool enabled = [] {
        int count{};
        auto** args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args) return false;
        bool optedIn{}, local{};
        unsigned endpoints{};
        for (int i = 1; i < count; ++i) {
            const std::wstring_view arg(args[i]);
            if (arg == L"-BrtNativeArmory") optedIn = true;
            if (arg.starts_with(L"-LogicServerURL=")) {
                ++endpoints;
                local = arg == L"-LogicServerURL=http://127.0.0.1:8000";
            }
        }
        LocalFree(args);
        return optedIn && local && endpoints == 1;
    }();
    return enabled;
}

// 选择页的卡片与展厅的模型是独立列表。用原版对象管理器准备模型，不造 UI 或武器替身。
inline bool HasModel(APBDisplayActor* actor) {
    if (!Valid(actor) || actor->IsActorBeingDestroyed() || !actor->IsA(APBDisplayWeapon::StaticClass())) return false;
    const auto* weapon = static_cast<APBDisplayWeapon*>(actor);
    return Valid(weapon->WeaponBody) && Valid(weapon->WeaponBody->SkeletalMesh);
}

inline bool CachedPreview(UPBShowRoomManager* show, FName id) {
    for (const auto& cached : show->CacheActorMap) {
        if (cached.Key() == id && HasModel(cached.Value())) return true;
    }
    return false;
}

inline bool PreparePreview(APlayerController* owner, FName role, FName id, const Entry& entry) {
    if (!Valid(owner)) return false;
    auto* show = static_cast<UPBShowRoomManager*>(
        USubsystemBlueprintLibrary::GetWorldSubsystem(owner, UPBShowRoomManager::StaticClass()));
    if (!Valid(show) || !show->ShowRoomStateMachine || !show->DisplayWeaponClass.Get()) return false;
    if (CachedPreview(show, id)) return true;
    auto* manager = static_cast<UPBDataTableManager*>(
        USubsystemBlueprintLibrary::GetEngineSubsystem(UPBDataTableManager::StaticClass()));
    if (!manager) return false;
    auto* weapon = Row<FPBWeaponDefinitionRow>(manager->WeaponDefinitionDataTable.Get(), "PBWeaponDefinitionRow",
        Name(entry.definition));
    if (!weapon) return false;
    auto* stock = Row<FPBWeaponConfigRow>(manager->WeaponConfigDataTable.Get(), "PBWeaponConfigRow",
        weapon->PropertyConfigID);
    if (!stock || !Valid(stock->Mesh3P)) return false;
    auto* cls = UKismetSystemLibrary::LoadClassAsset_Blocking(weapon->WeaponClass);
    if (!Valid(cls) || !cls->IsSubclassOf(APBWeapon::StaticClass())) return false;
    TSoftObjectPtr<UObject> configRef{};
    static_cast<FSoftObjectPtr&>(configRef) = static_cast<const FSoftObjectPtr&>(weapon->DefaultConfig);
    auto* config = UKismetSystemLibrary::LoadAsset_Blocking(configRef);
    if (!Valid(config) || !config->IsA(UPBWeaponDefaultConfig::StaticClass())) return false;
    // FocusItem 使用这个缓存。仅得到一个临时 Actor 不代表原版卡片能找到展品。
    show->SpawnInventory(role, id);
    return Valid(show) && CachedPreview(show, id);
}

inline void RefreshList(UObject* object, std::string_view event) {
    if (event != "Function UMG_ListCSTM_Inventory.UMG_ListCSTM_Inventory_C.K2_OnRefreshList" ||
        !object || !LocalLobby() || !object->IsA(UPBListCSTM_Inventory::StaticClass())) return;
    auto* list = static_cast<UPBListCSTM_Inventory*>(object);
    auto* owner = list->GetOwningPlayer();
    auto* editor = owner ? static_cast<UPBCustomizeUIManager*>(
        USubsystemBlueprintLibrary::GetLocalPlayerSubsystem(owner, UPBCustomizeUIManager::StaticClass())) : nullptr;
    const auto role = editor ? editor->GetEditingCharacterID() : list->CharacterID;
    const auto slot = editor ? editor->GetEditingCharacterSlotType() : list->CharacterSlotType;
    static thread_local bool refreshing{};
    if (refreshing) return;
    for (const auto& entry : entries) if (role == Name(entry.role) && slot == entry.slot) {
        if (!Extend() || list->ItemList.Num() < 1 || list->ItemList.Num() > 64) return;
        const auto id = Name(entry.id);
        refreshing = true;
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset{refreshing};
        const auto ready = PreparePreview(owner, role, id, entry);
        if (!Valid(list)) return;
        if (ready) {
            if (!Contains(list->ItemList, id)) list->ItemList.Add(id);
        } else {
            // 资源未就绪时不留下一个能点却没有原版模型的卡片；重开武器槽会重新准备。
            for (int i = list->ItemList.Num() - 1; i >= 0; --i)
                if (list->ItemList[i] == id) list->ItemList.Remove(i);
        }
        Note("preview", id.ToString(), ready ? "ready" : "not-ready");
        return;
    }
}
}
