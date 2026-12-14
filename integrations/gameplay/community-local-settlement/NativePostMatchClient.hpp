#pragma once

#include "../Client/DeathMenu.sdk.hpp"
#include "../Logging/LogManager.h"
#include "../SDK/UMG_EndGameWidget_parameters.hpp"
#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace brt::local_settlement {

using namespace SDK;
using Clock = std::chrono::steady_clock;

struct Summary {
    UGameInstance* instance{};
    UPBLocalPlayer* owner{};
    Clock::time_point expires{};
    Clock::time_point retry{};
    Clock::time_point enteredLobby{};
    TSoftObjectPtr<UObject> page{};
    bool active{}, dataReady{};
    bool refreshing{};
    bool careerRefreshPending{};
    bool profileQueried{};
};

inline Summary summary;

inline void Trace(std::string_view event) {
    const std::string line = "[BRT-POSTMATCH] " + std::string(event);
    ClientLog(line);
    try {
        std::error_code ignored;
        std::filesystem::create_directory("logs", ignored);
        std::ofstream file("logs/BRT-postmatch-" + std::to_string(GetCurrentProcessId()) + ".log", std::ios::app);
        file << line << '\n';
    } catch (...) {}
}

inline bool QueryProfileIfReady(UPBLocalPlayer& local, UPBCareerManager* fallbackCareer = nullptr) {
    if (!local.PlayerController || !local.PlayerController->PlayerState) return false;
    auto* career = fallbackCareer;
    if (!career) {
        career = static_cast<UPBCareerManager*>(
            USubsystemBlueprintLibrary::GetLocalPlayerSubSystemFromPlayerController(
                local.PlayerController, UPBCareerManager::StaticClass()));
    }
    if (!career) return false;
    const auto user = local.GetDefaultIDStr();
    if (!user.IsValid()) return false;
    career->QueryUserProfileData(user);
    Trace("native-profile-queried");
    return true;
}

inline bool ManagedLobby() {
    static const bool enabled = GetEnvironmentVariableW(L"BRT_PROGRESSION_RULES", nullptr, 0) > 1;
    return enabled;
}

inline bool Lobby(const UWorld& world) {
    return !world.NetDriver || !world.NetDriver->ServerConnection;
}

inline void ClientEvent(UObject* object, std::string_view event, void* args) {
    constexpr std::string_view exit = "Function ProjectBoundary.PBPlayerController.ClientGameHasEnded";
    constexpr std::string_view activated = "Function UMG_EndGameWidget.UMG_EndGameWidget_C.BP_OnActivated";
    constexpr std::string_view refresh = "Function UMG_EndGameWidget.UMG_EndGameWidget_C.K2_RefreshUIData";
    constexpr std::string_view challengeRefresh = "Function UMG_EndGameChallengePage.UMG_EndGameChallengePage_C.K2_RefreshPage";
    constexpr std::string_view careerActivated = "Function UMG_CareerPage.UMG_CareerPage_C.BP_OnActivated";
    if (!ManagedLobby() || !object ||
        (event != exit && event != activated && event != refresh && event != challengeRefresh && event != careerActivated)) return;

    auto* world = UWorld::GetWorld();
    auto* instance = world ? world->OwningGameInstance : nullptr;
    if (!instance || !instance->LocalPlayers.IsValidIndex(0)) return;
    auto* player = instance->LocalPlayers[0];
    if (!player || !player->IsA(UPBLocalPlayer::StaticClass())) return;
    auto* local = static_cast<UPBLocalPlayer*>(player);
    const auto now = Clock::now();
    if (event == exit) {
        if (local->PlayerController != object) return;
        summary = {};
        if (BrtDeathMenu::ResolveRoomPlayer(world, local, now).pc != object) return;
        summary = {instance, local, now + std::chrono::minutes(2)};
        summary.careerRefreshPending = true;
        Trace("native-exit-received");
        return;
    }
    if (!Lobby(*world)) return;
    if (event == careerActivated) {
        if (summary.owner == local && summary.instance == instance &&
            summary.careerRefreshPending && !summary.profileQueried && QueryProfileIfReady(*local)) {
            summary.profileQueried = true;
            summary.careerRefreshPending = false;
        }
        return;
    }
    if (summary.owner != local || summary.instance != instance) return;
    if (event == challengeRefresh) {
        if (!object->IsA(UPBEndGameChallengePage::StaticClass())) return;
        auto* page = static_cast<UPBEndGameChallengePage*>(object);
        if (page->GetOwningLocalPlayer() != local) return;
        // The settlement updates every changed counter. This copy only drives the post-match cards.
        auto& rows = page->Progressions;
        for (int i = rows.Num() - 1; i >= 0; --i) {
            if (!rows[i] || rows[i]->ProgressionState != EPBQuestModuleState::Completed) rows.Remove(i);
        }
        return;
    }
    if (now > summary.expires || !object->IsA(UPBEndGameWidget::StaticClass())) return;
    auto* page = static_cast<UPBEndGameWidget*>(object);
    if (page->GetOwningLocalPlayer() != local) return;
    if (event == activated) summary.page = UKismetSystemLibrary::Conv_ObjectToSoftObjectReference(page);
    if (event == refresh && args && static_cast<Params::UMG_EndGameWidget_C_K2_RefreshUIData*>(args)->bDataReady &&
        page->PBCareerManager) {
        const auto persisted = page->PBCareerManager->GetLastPostMatchSettlementData();
        if (persisted.ParticipatingTeams.Num() > 0 && !summary.dataReady) {
            summary.dataReady = true;
            Trace("native-data-ready");
        }
    }
}

inline void ClientTick(UWorld& world, UPBLocalPlayer& local) {
    const auto now = Clock::now();
    if (summary.refreshing || summary.owner != &local || summary.instance != world.OwningGameInstance ||
        now > summary.expires || !Lobby(world)) return;
    if (summary.enteredLobby == Clock::time_point{}) summary.enteredLobby = now;
    if (now < summary.retry) return;
    summary.retry = now + std::chrono::seconds(2);
    summary.refreshing = true;

    UPBEndGameWidget* page = nullptr;
    if (summary.page.WeakPtr.ObjectSerialNumber > 0) {
        auto* raw = UKismetSystemLibrary::Conv_SoftObjectReferenceToObject(summary.page);
        if (UKismetSystemLibrary::IsValid(raw) && raw->IsA(UPBEndGameWidget::StaticClass())) {
            page = static_cast<UPBEndGameWidget*>(raw);
        }
    }
    const bool pageActive = page && page->GetOwningLocalPlayer() == &local && page->IsActivated();
    if (pageActive) {
        if (!summary.active) {
            summary.active = true;
            Trace("native-page-active");
        }
        if (!summary.dataReady && page->PBCareerManager) {
            QueryProfileIfReady(local, page->PBCareerManager);
            page->RefreshDataFromDataSource();
        }
    } else if (summary.careerRefreshPending && !summary.profileQueried &&
               (summary.active || now - summary.enteredLobby >= std::chrono::seconds(6))) {
        // Query full career datapoints once the post-match upgrade screen finishes (or if settlement UI never opened),
        // so LastPlayerLevel->PlayerLevel animation is preserved on UMG_EndGameUpgradePage and Career stats refresh.
        if (QueryProfileIfReady(local)) {
            summary.profileQueried = true;
            summary.careerRefreshPending = false;
        }
    }
    summary.refreshing = false;
}

} // namespace brt::local_settlement
