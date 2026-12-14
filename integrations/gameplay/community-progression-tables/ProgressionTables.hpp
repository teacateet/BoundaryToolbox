#pragma once

#include <Windows.h>
#ifdef GetCommandLine
#undef GetCommandLine
#endif

#include "../Libs/json.hpp"
#include "../SDK/ProjectBoundary_classes.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace brt::progression_tables {

using namespace SDK;
using Json = nlohmann::json;

inline constexpr int schemaVersion = 1;
inline constexpr int buildId = 14530908;

inline std::string Id(const FName& name) {
    return name == FName{} ? std::string{} : name.ToString();
}

template<class Table>
UDataTable* LoadTable(const TSoftObjectPtr<Table>& reference) {
    if (reference.ObjectID.AssetPathName == FName{}) return nullptr;

    TSoftObjectPtr<UObject> asset;
    static_cast<FSoftObjectPtr&>(asset) = reference;
    auto* object = UKismetSystemLibrary::Conv_SoftObjectReferenceToObject(asset);
    if (!object) object = UKismetSystemLibrary::LoadAsset_Blocking(asset);
    return object && object->IsA(UDataTable::StaticClass()) ? static_cast<UDataTable*>(object) : nullptr;
}

template<class Row, class Read>
bool ReadRows(UDataTable* table, const char* rowType, Read&& read) {
    if (!table || !table->RowStruct || table->RowStruct->GetName() != rowType || table->RowMap.Num() <= 0)
        return false;
    for (const auto& entry : table->RowMap) {
        if (entry.Key() != FName{} && entry.Value())
            read(entry.Key().ToString(), *reinterpret_cast<const Row*>(entry.Value()));
    }
    return true;
}

inline Json AccountExp(UDataTable* table) {
    Json values = Json::object();
    ReadRows<FPBPlayerLevelExpRow>(table, "PBPlayerLevelExpRow", [&](const std::string& id, const auto& row) {
        if (std::isfinite(row.RequireEXP)) values[id] = row.RequireEXP;
    });
    return values;
}

inline Json OperatorExp(UDataTable* table) {
    Json operators = Json::object();
    ReadRows<FPBCharacterLevelExpRow>(table, "PBCharacterLevelExpRow", [&](const std::string& id, const auto& row) {
        Json values = Json::array();
        for (int i = 0; i < row.LevelExp.Num(); ++i) values.push_back(row.LevelExp[i]);
        operators[id] = {{"firstLevel", row.InitialLevel}, {"maxLevel", row.MaxLevel}, {"nativeExp", values}};
    });
    return operators;
}

inline Json Quests(UDataTable* table) {
    Json quests = Json::object();
    ReadRows<FPBQuestRow>(table, "PBQuestRow", [&](const std::string& id, const auto& row) {
        Json conditions = Json::array();
        for (int i = 0; i < row.EventArray.Num(); ++i) {
            const auto& event = row.EventArray[i];
            conditions.push_back({{"eventId", Id(event.EventID)}, {"requirement", event.Requirement}});
        }
        const auto relation = row.EventLogicRelation;
        const char* logic = relation == EEventLogicRelation::AND ? "and" :
                            relation == EEventLogicRelation::OR ? "or" : "none";
        quests[id] = {{"logic", logic}, {"conditions", conditions}, {"nativeType", int(row.QuestType)}};
    });
    return quests;
}

inline Json Events(UDataTable* table) {
    Json events = Json::object();
    if (!ReadRows<FPBStateMachineEventRow>(table, "PBStateMachineEventRow", [&](const std::string& id, const auto& row) {
        const UClass* stateMachine = row.StateMachineClass;
        events[id] = {{"stateMachine", stateMachine ? stateMachine->GetName() : ""}};
    })) {
        ReadRows<FPBServerEventRow>(table, "PBServerEventRow", [&](const std::string& id, const auto& row) {
            events[id] = {{"nativeType", int(row.Type)}};
        });
    }
    return events;
}

inline const char* ProgressionKind(EPBProgressionType type) {
    switch (type) {
    case EPBProgressionType::PlayerLevel: return "account-level";
    case EPBProgressionType::CharacterLevel: return "operator-level";
    case EPBProgressionType::WeaponMaster: return "weapon-master";
    case EPBProgressionType::WeaponMain: return "weapon-main";
    case EPBProgressionType::WeaponChallenge: return "weapon-challenge";
    default: return "unknown";
    }
}

inline Json Unlocks(UDataTable* table, const Json& quests, const Json& events) {
    Json rules = Json::object();
    ReadRows<FPBProgressionRow>(table, "PBProgressionRow", [&](const std::string& id, const auto& row) {
        Json prerequisites = Json::array();
        for (int i = 0; i < row.PreProgressionIDArray.Num(); ++i)
            prerequisites.push_back(Id(row.PreProgressionIDArray[i]));

        Json rewards = Json::array();
        for (int i = 0; i < row.ItemArray.Num(); ++i) {
            const auto& reward = row.ItemArray[i];
            rewards.push_back({{"itemId", Id(reward.ItemId)}, {"amount", reward.ItemAmount}});
        }

        const auto questId = Id(row.QuestID);
        const auto quest = quests.find(questId);
        Json conditions = Json::array();
        std::string logic = "none";
        if (quest != quests.end()) {
            conditions = quest->at("conditions");
            logic = quest->at("logic").get<std::string>();
        }
        for (auto& condition : conditions) {
            condition["kind"] = "unknown";
            const auto event = events.find(condition.at("eventId").get<std::string>());
            if (event != events.end()) condition["nativeEvent"] = *event;
        }
        rules[id] = {{"id", id}, {"kind", ProgressionKind(row.Type)}, {"nativeType", int(row.Type)},
                     {"questId", questId}, {"prerequisites", prerequisites}, {"inherit", row.Inherit},
                     {"rewards", rewards}, {"logic", logic}, {"conditions", conditions}};
    });

    Json ordered = Json::array();
    for (auto& rule : rules) ordered.push_back(std::move(rule));
    return ordered;
}

inline Json StoreProducts(UDataTable* table) {
    Json products = Json::object();
    ReadRows<FPBStoreProductRow>(table, "PBStoreProductRow", [&](const std::string& id, const auto& row) {
        Json items = Json::array();
        for (int i = 0; i < row.RewardItemList.Num(); ++i) items.push_back(Id(row.RewardItemList[i]));

        Json prices = Json::array();
        for (int i = 0; i < row.PaymentMethodArray.Num(); ++i) {
            const auto& method = row.PaymentMethodArray[i];
            prices.push_back({{"currencyType", int(method.CurrencyType)}, {"amount", method.CurrencyAmount},
                              {"discount", method.DisCount}});
        }
        products[id] = {{"items", items}, {"prices", prices}, {"display", row.bIsDisplay},
                        {"itemType", int(row.Description.ContainItemType)}, {"grade", int(row.Description.ProductGrade)}};
    });
    return products;
}

inline Json Capture() {
    const auto* manager = static_cast<UPBDataTableManager*>(
        USubsystemBlueprintLibrary::GetEngineSubsystem(UPBDataTableManager::StaticClass()));
    if (!manager) return nullptr;

    auto* accountTable = LoadTable(manager->PlayerLevelExpDataTable);
    auto* operatorTable = LoadTable(manager->CharacterLevelExpDataTable);
    auto* questTable = LoadTable(manager->QuestDefinitionDataTable);
    auto* progressionTable = LoadTable(manager->ProgressionDefinitionDataTable);
    auto* eventTable = LoadTable(manager->ProgressionEventsDefinitionDataTable);
    auto* serverEventTable = LoadTable(manager->ServerEventsDefinitionDataTable);
    auto* storeTable = LoadTable(manager->StoreProductDefinitionDataTable);
    auto account = AccountExp(accountTable);
    auto operators = OperatorExp(operatorTable);
    auto quests = Quests(questTable);
    auto events = Events(eventTable);
    events.update(Events(serverEventTable));
    auto unlocks = Unlocks(progressionTable, quests, events);
    if (account.empty() || operators.empty() || quests.empty() || unlocks.empty()) return nullptr;

    Json sources = Json::object();
    const std::pair<const char*, UDataTable*> tables[] = {
        {"account", accountTable}, {"operators", operatorTable}, {"quests", questTable},
        {"progression", progressionTable}, {"progressionEvents", eventTable}, {"serverEvents", serverEventTable},
        {"storeProducts", storeTable}};
    for (const auto& [name, table] : tables) {
        if (table) sources[name] = {{"path", table->GetFullName()}, {"rows", table->RowMap.Num()},
                                   {"rowType", table->RowStruct ? table->RowStruct->GetName() : ""}};
    }

    return {{"schemaVersion", schemaVersion}, {"buildId", buildId}, {"source", "native-datatable"},
            {"tables", sources}, {"nativeAccountExp", account}, {"nativeOperatorExp", operators},
            {"nativeEvents", events}, {"unlocks", unlocks}, {"nativeStoreProducts", StoreProducts(storeTable)}};
}

inline std::filesystem::path OutputPath() {
    constexpr auto variable = L"BRT_PROGRESSION_RULES";
    const auto length = GetEnvironmentVariableW(variable, nullptr, 0);
    if (length < 2 || length > 32767) return {};
    std::wstring value(length, L'\0');
    const auto copied = GetEnvironmentVariableW(variable, value.data(), length);
    if (copied != length - 1) return {};
    value.resize(copied);
    std::filesystem::path path(value);
    return path.is_absolute() ? path : std::filesystem::path{};
}

inline bool Write(const std::filesystem::path& path, const Json& rules) {
    const auto data = rules.dump(-1, ' ', false, Json::error_handler_t::replace);
    auto temp = path;
    temp += L".tmp." + std::to_wstring(GetCurrentProcessId());
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    if (file && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}

// Run on the managed local client's game thread as soon as the title world is available.
inline void Tick(UWorld* world) {
    using Clock = std::chrono::steady_clock;
    static const auto output = OutputPath();
    static Clock::time_point nextAttempt;
    static bool complete = false;
    if (complete || output.empty() || !world || !world->OwningGameInstance) return;

    const auto now = Clock::now();
    if (now < nextAttempt) return;
    nextAttempt = now + std::chrono::seconds(2);
    try {
        // The timeout is also the guard against re-entry from engine asset resolution.
        const auto rules = Capture();
        if (!rules.is_null()) complete = Write(output, rules);
    } catch (const std::exception&) {
        // Keep the last completed export available and retry after the timeout.
    }
}

} // namespace brt::progression_tables
