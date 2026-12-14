#pragma once

#include "LocalSettlementState.hpp"
#include "ModeLayer.hpp"
#include "Reconnect.hpp"
#include "../Config/Config.h"
#include "../Logging/LogManager.h"
#include "../SDK/ProjectBoundary_parameters.hpp"
#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <thread>

namespace brt::local_settlement {

using namespace SDK;

inline bool Enabled() {
    static const bool requested = [] {
        char value[2]{};
        return !GetEnvironmentVariableW(L"BRT_SHARED_ROOM", nullptr, 0) &&
               GetEnvironmentVariableA("BRT_LOCAL_POSTMATCH", value, sizeof(value)) == 1 && value[0] == '1';
    }();
    return requested && Config.IsPvE;
}

inline APBGameMode* LocalMode(UWorld* world) {
    if (!Enabled() || !world || !world->AuthorityGameMode ||
        !world->AuthorityGameMode->IsA(APBGameMode::StaticClass())) return nullptr;
    return static_cast<APBGameMode*>(world->AuthorityGameMode);
}

inline APBGameState* StateFor(APBGameMode& mode) {
    auto* state = mode.GameState;
    return state && state->IsA(APBGameState::StaticClass()) ? static_cast<APBGameState*>(state) : nullptr;
}

inline APBPlayerController* OnlyHuman(UNetDriver& driver) {
    APBPlayerController* owner = nullptr;
    for (auto* connection : driver.ClientConnections) {
        if (!connection || !connection->PlayerController || !connection->PlayerController->IsA(APBPlayerController::StaticClass()))
            continue;
        auto* pc = static_cast<APBPlayerController*>(connection->PlayerController);
        if (pc->NetConnection != connection || pc->IsActorBeingDestroyed() || !pc->HasAuthority() ||
            !pc->PBPlayerState || pc->PBPlayerState != pc->PlayerState || pc->PBPlayerState->bIsABot) continue;
        if (owner) return nullptr;
        owner = pc;
    }
    return owner;
}

inline std::string ModeId(const APBGameMode& mode) {
    const auto name = mode.Class->GetName();
    const auto alias = brt::levels::ModeLayer(name);
    if (!alias.empty()) return std::string(alias);
    const auto native = mode.ModeInfo.ModeAliasName.ToString();
    return native == "None" ? "" : native;
}

inline const char* Outcome(EPBGameResult value) {
    switch (value) {
    case EPBGameResult::Won: return "won";
    case EPBGameResult::Lost: return "lost";
    case EPBGameResult::Draw: return "draw";
    default: return nullptr;
    }
}

inline int Nonnegative(int value) { return (std::max)(0, value); }

inline int PlayerScore(const APBPlayerState& state) {
    const auto score = state.GetPlayerScore();
    if (!std::isfinite(score) || score <= 0.f) return 0;
    constexpr int cap = (std::numeric_limits<int>::max)();
    return score >= static_cast<float>(cap) ? cap : static_cast<int>(score);
}

inline int Experience(APBGameMode& mode, int score) {
    // Resolve the game mode's Blueprint override before considering its base event.
    for (auto* cls = mode.Class; cls && cls != APBGameMode::StaticClass(); cls = static_cast<UClass*>(cls->Super)) {
        auto* calculate = cls->GetFunction(cls->GetName(), "CalculateMatchExperience");
        if (!calculate) continue;
        Params::PBGameMode_CalculateMatchExperience params{};
        params.PlayerScore = score;
        mode.ProcessEvent(calculate, &params);
        return Nonnegative(params.ReturnValue);
    }
    // The base Blueprint event has no implementation in local modes without an override.
    return score;
}

inline std::string Role(const APBPlayerState& state) {
    for (const FName id : {state.PossessedCharacterId, state.UsageCharacterID, state.SelectedCharacterID}) {
        if (id == FName{}) continue;
        auto role = UpperAscii(id.ToString());
        if (IsKnownOperator(role)) return role;
    }
    return {};
}

struct AccuracyCounters {
    int shotsFired = 0;
    int shotsHit = 0;
};

inline AccuracyCounters ReadAccuracyCounters(const APBPlayerState& state) {
    // Matches APBPlayerState::GetAccuracy: ShotsFired at +0x3C8, ShotsHit at +0x3CC.
    static_assert(offsetof(APBPlayerState, Pad_3C0) == 0x03C0);
    static_assert(sizeof(APBPlayerState::Pad_3C0) == 0x10);
    std::int32_t fired = 0;
    std::int32_t hit = 0;
    std::memcpy(&fired, &state.Pad_3C0[8], sizeof(fired));
    std::memcpy(&hit, &state.Pad_3C0[12], sizeof(hit));
    const int safeHit = Nonnegative(hit);
    int safeFired = Nonnegative(fired);
    if (safeFired == 0) {
        safeFired = Nonnegative(state.GetNumBulletsFired()) + Nonnegative(state.GetNumRocketsFired());
    }
    safeFired = (std::max)(safeFired, safeHit);
    return {safeFired, safeHit};
}

inline std::string ActiveWeaponId(const APBPlayerController& pc, std::string_view role) {
    if (!pc.Pawn || !pc.Pawn->IsA(APBCharacter::StaticClass())) return {};
    auto* ch = static_cast<APBCharacter*>(pc.Pawn);
    auto* weapon = ch->GetCurrentWeapon();
    if (!weapon) return {};
    std::string raw;
    const auto id = weapon->GetWeaponId();
    if (id != FName{}) raw = id.ToString();
    if (raw.empty() || raw == "None") {
        const auto netId = weapon->PartNetworkConfig.WeaponID;
        if (netId != FName{}) raw = netId.ToString();
    }
    if (raw.empty() || raw == "None" || !IsSafeId(raw)) return {};
    return ScopedWeaponId(raw, role);
}

inline bool UsesIronSight(const FPBWeaponNetworkConfig& config) {
    bool iron = false;
    for (int part = 0; part < config.WeaponPartSlotTypeArray.Num() && config.WeaponPartConfigs.IsValidIndex(part); ++part) {
        const auto slot = config.WeaponPartSlotTypeArray[part];
        const auto id = config.WeaponPartConfigs[part].WeaponPartID.ToString();
        if (id.empty() || id == "None") continue;
        if (slot == EPBPartSlotType::Sight_Optical && id.find("_SGT-IRON-") == std::string::npos) return false;
        if ((slot == EPBPartSlotType::Sight_Iron || slot == EPBPartSlotType::Sight_Optical) &&
            id.find("_SGT-IRON-") != std::string::npos) iron = true;
    }
    return iron;
}

struct RoleStat {
    int kills = 0;
    int deaths = 0;
    int streak = 0;
    std::uint64_t activeMs = 0;
};

struct Participant {
    spawn::Member member;
    reconnect::Identity state;
    std::string sampledRole;
    int deaths = 0;
    int shotsFired = 0;
    int shotsHit = 0;
    std::uint64_t lastTickMs = 0;
    std::map<std::string, RoleStat> roles;
};

enum class ArchiveStatus { Waiting, Sending, Saved, Failed };
inline Match match;
inline CombatStats combat;
inline std::optional<Participant> participant;
inline std::atomic<ArchiveStatus> archiveStatus{ArchiveStatus::Waiting};
inline std::atomic<bool> archiving{false};
inline thread_local bool sendingExit = false;

inline const std::optional<spawn::RoomHttp>& Room() {
    static const auto room = spawn::RoomHttp::FromLocalServer();
    return room;
}

inline Stage ReadStage(const APBGameMode& mode, const APBGameState& gs) {
    return (std::max)({NativeStage(gs.RoundState.ToString()), NativeStage(mode.RoundState.ToString()),
                       NativeStage(mode.MatchSubState.ToString())});
}

inline void ObserveParticipant(APBPlayerController& pc, std::uint64_t now) {
    const auto& room = Room();
    if (!room) return;
    auto& ps = *pc.PBPlayerState;
    const auto steam = ps.GetDefaultIDStr().ToString();
    const auto connection = reconnect::ConnectionFor(steam, pc);
    if (connection.empty()) return;
    if (ps.bOnlySpectator || ps.bIsSpectator) return;
    const auto counters = ReadAccuracyCounters(ps);
    if (!participant || participant->member.connection != connection) {
        if (!login::IsSteamAccount(steam) || (participant && participant->member.steam != steam)) return;
        if (!participant) {
            participant.emplace(Participant{{room->RoomId(), connection, steam}, reconnect::Identity(&ps)});
            participant->shotsFired = counters.shotsFired;
            participant->shotsHit = counters.shotsHit;
            participant->lastTickMs = now;
            ServerLog("[BRT-POSTMATCH] owner-confirmed");
        } else {
            participant->state = reconnect::Identity(&ps);
            participant->member.connection = connection;
            participant->sampledRole.clear();
            participant->deaths = ps.GetDeaths();
            participant->shotsFired = counters.shotsFired;
            participant->shotsHit = counters.shotsHit;
            participant->lastTickMs = now;
        }
    }
    if (!match.Played() || match.Ended()) {
        participant->lastTickMs = now;
        return;
    }
    const std::uint64_t deltaMs = participant->lastTickMs && now > participant->lastTickMs
        ? (std::min)(now - participant->lastTickMs, std::uint64_t{1000})
        : 0;
    participant->lastTickMs = now;

    const auto role = Role(ps);
    const int deaths = ps.GetDeaths();
    if (!role.empty()) {
        auto& stats = participant->roles[role];
        stats.activeMs += deltaMs;
        if (participant->sampledRole == role && deaths > participant->deaths) stats.deaths += deaths - participant->deaths;
        const int deltaFires = (std::max)(0, counters.shotsFired - participant->shotsFired);
        const int deltaHits = (std::max)(0, counters.shotsHit - participant->shotsHit);
        if (deltaFires > 0 || deltaHits > 0) {
            const auto weaponId = ActiveWeaponId(pc, role);
            if (!weaponId.empty()) combat.RecordWeaponShots(weaponId, role, deltaFires, deltaHits);
        }
    }
    participant->sampledRole = role;
    participant->deaths = deaths;
    participant->shotsFired = counters.shotsFired;
    participant->shotsHit = counters.shotsHit;
}

inline bool ObserveServerEvent(UObject* object, std::string_view event, void* parms) {
    if (!Enabled() || !object) return false;
    const bool exit = event == "Function ProjectBoundary.PBPlayerController.ClientGameHasEnded";
    const bool end = event.ends_with(".K2_MatchHasEnded") || event.ends_with(".K2_StartMatchEnding") ||
        event.ends_with(".K2_StartShowingMatchResult") || event == "Function ProjectBoundary.PBPlayerController.ClientMatchHasEnded";
    const bool kill = event == "Function ProjectBoundary.PBPlayerState.InformAboutKill";
    const bool medal = event == "Function ProjectBoundary.PBGameMode.OnTriggerCompletedMedalEvent";
    if (!exit && !end && !kill && !medal) return false;
    auto* world = UWorld::GetWorld();
    auto* mode = LocalMode(world);
    if (!mode) return false;
    auto* pc = world->NetDriver ? OnlyHuman(*world->NetDriver) : nullptr;
    if (medal) {
        if (object == mode && parms && pc && participant && match.Played() &&
            archiveStatus.load() == ArchiveStatus::Waiting && participant->state.Object() == pc->PBPlayerState) {
            // The native medal delegate supplies the statistics ID for every awarded medal.
            const auto& award = *static_cast<const Params::PBGameMode_OnTriggerCompletedMedalEvent*>(parms);
            if (award.TriggerController == pc) combat.RecordMedal(award.EventID.ToString());
        }
        return false;
    }
    auto* gs = StateFor(*mode);
    if (exit && pc == object) {
        if (sendingExit) return false;
        if (match.ExitSent()) return true;
        if (gs && mode->GetMatchState().ToString() != "Aborted") {
            match.Observe(false, ReadStage(*mode, *gs), gs->HasMatchEnded(), GetTickCount64());
        }
        return match.RequestExit();
    }
    if (end && (object == pc || object == gs || object == mode)) match.End(GetTickCount64());
    if (!kill || !parms || !participant || !match.Played() || match.Ended() ||
        !pc || pc->PBPlayerState != object || participant->state.Object() != object) return false;
    const auto& info = *static_cast<const Params::PBPlayerState_InformAboutKill*>(parms);
    if (info.KillerPlayerState != object) return false;

    const auto& result = info.KillResult;
    const auto itemStr = result.ItemId.ToString();
    auto role = OperatorFromWeaponId(itemStr);
    if (role.empty()) role = Role(*pc->PBPlayerState);
    if (role.empty()) role = participant->sampledRole;
    if (!role.empty()) {
        auto& stats = participant->roles[role];
        ++stats.kills;
        stats.streak = (std::max)(stats.streak, Nonnegative(result.KillingStreakCount));
    }
    const bool head = result.HitZone == EPBHitZone::Head || result.HitZone == EPBHitZone::Face;
    combat.RecordKill(itemStr, role, head, result.KillDistance >= 5000.f, result.KillDistance);
    return false;
}

inline EPBGameResult ReadOutcome(const APBGameState& gs, const APBPlayerState& state) {
    const auto result = state.GetMatchResult();
    if (result != EPBGameResult::None) return result;
    const auto matchResult = gs.GetMatchResult();
    const int team = state.GetTeamId();
    if (matchResult.RoundResults.Num() == 0 || !matchResult.TeamMatchScores.IsValidIndex(team)) return result;
    const int winner = matchResult.MatchWinnerTeamID;
    if (matchResult.TeamMatchScores.IsValidIndex(winner)) return team == winner ? EPBGameResult::Won : EPBGameResult::Lost;
    if (winner == -1 && matchResult.TeamMatchScores.Num() == 2 &&
        matchResult.TeamMatchScores[0] == matchResult.TeamMatchScores[1]) return EPBGameResult::Draw;
    return result;
}

inline spawn::Json OperatorStats(const APBPlayerState& state, int score, int xp) {
    std::map<std::string, int> scores;
    for (const auto& kv : state.MatchCharacterScoreMap) {
        const auto role = UpperAscii(kv.Key().ToString());
        if (IsKnownOperator(role)) scores[role] = Nonnegative(kv.Value());
    }
    std::map<std::string, int> scopedKills;
    for (const auto& [wId, wStats] : combat.weapons) {
        const auto op = OperatorFromWeaponId(wId);
        if (!op.empty()) scopedKills[op] += wStats.kills;
    }
    if (scores.empty() && participant->roles.size() == 1) scores.emplace(participant->roles.begin()->first, score);
    std::int64_t sum = 0;
    for (const auto& [role, points] : scores) sum += points;
    const auto basis = (std::max)(sum, static_cast<std::int64_t>(score));
    auto rows = spawn::Json::object();
    for (const auto& [role, points] : scores) {
        rows[role] = {{"score", points}, {"xp", basis > 0 ? xp * std::int64_t(points) / basis : 0}};
    }
    int totalSeconds = 0;
    for (const auto& [role, stats] : participant->roles) {
        auto& row = rows[role];
        if (row.is_null()) row = {{"xp", 0}, {"score", 0}};
        row["kills"] = (std::max)(stats.kills, scopedKills[role]);
        row["deaths"] = stats.deaths;
        row["maxKillStreak"] = stats.streak;
        int secs = static_cast<int>((stats.activeMs + 500) / 1000);
        if (secs == 0 && stats.activeMs > 0) secs = 1;
        if (secs > 0) {
            row["usageTime"] = secs;
            totalSeconds += secs;
        }
    }
    for (const auto& [op, kills] : scopedKills) {
        if (kills <= 0) continue;
        auto& row = rows[op];
        if (row.is_null()) row = {{"xp", 0}, {"score", 0}};
        if (!row.contains("kills") || row["kills"].get<int>() < kills) row["kills"] = kills;
    }
    if (totalSeconds == 0 && rows.size() == 1 && state.PlayingGameTime > 0) {
        rows.begin().value()["usageTime"] = Nonnegative(state.PlayingGameTime);
    }
    return rows;
}

inline spawn::Json WeaponStats(const APBPlayerState& state) {
    auto fallbackRole = Role(state);
    if (fallbackRole.empty() && participant) fallbackRole = participant->sampledRole;
    struct FloorEntry {
        std::string canonicalId;
        int kills = 0;
        bool iron = false;
    };
    std::map<std::string, FloorEntry> totals;
    for (int i = 0; i < state.StatWeaponKillArray.Num(); ++i) {
        const auto& equipped = state.StatWeaponKillArray[i];
        const auto raw = equipped.PartIDInfo.WeaponID.ToString();
        const auto scoped = ScopedWeaponId(raw, fallbackRole);
        const auto base = UpperAscii(BaseWeaponId(scoped));
        if (base.empty() || base == "NONE" || !IsSafeId(scoped) || equipped.Count <= 0) continue;
        const auto key = UpperAscii(scoped);
        auto& entry = totals[key];
        if (entry.canonicalId.empty()) entry.canonicalId = scoped;
        entry.kills += equipped.Count;
        if (UsesIronSight(equipped.PartIDInfo)) entry.iron = true;
    }
    for (const auto& [key, info] : totals) {
        combat.MergeWeaponFloor(info.canonicalId, info.kills, fallbackRole);
        if (info.iron) combat.weapons[info.canonicalId].ironSightKills = info.kills;
    }
    auto rows = spawn::Json::object();
    for (const auto& [id, stats] : combat.weapons) {
        spawn::Json row{{"kills", stats.kills}, {"headshots", stats.headshots},
                        {"killsAt50m", stats.killsAt50m}, {"ironSightKills", stats.ironSightKills}};
        if (stats.fires > 0) row["fires"] = stats.fires;
        if (stats.hits > 0) row["hits"] = stats.hits;
        if (stats.damage > 0) row["damage"] = stats.damage;
        rows[id] = std::move(row);
    }
    return rows;
}

inline spawn::Json Teams(const APBGameState& gs, const APBPlayerState& owner) {
    std::map<int, spawn::Json> players;
    auto record = [&](const APBPlayerState& state, std::string id) {
        if (state.bIsSpectator || state.bOnlySpectator || state.GetTeamId() < 0) return;
        auto& members = players[state.GetTeamId()];
        if (members.is_null()) members = spawn::Json::array();
        if (members.size() >= 32) return;
        members.push_back({
            {"userId", std::move(id)}, {"nickName", SanitizeNick(state.GetPlayerName().ToWString())},
            {"score", PlayerScore(state)}, {"kills", Nonnegative(state.GetKills())},
            {"assists", Nonnegative(state.GetAssist())}, {"deaths", Nonnegative(state.GetDeaths())},
        });
    };
    record(owner, participant->member.steam);
    for (int i = 0; i < gs.PlayerArray.Num(); ++i) {
        auto* state = gs.PlayerArray[i];
        if (state && state != &owner && state->bIsABot && state->IsA(APBPlayerState::StaticClass())) {
            record(*static_cast<APBPlayerState*>(state), "Bot_" + std::to_string(i));
        }
    }
    const auto scores = gs.GetTeamMatchScores();
    const auto ownerOutcome = ReadOutcome(gs, owner);
    auto rows = spawn::Json::array();
    for (auto& [id, members] : players) {
        const bool mine = id == owner.GetTeamId();
        const char* result = ownerOutcome == EPBGameResult::Draw ? "Draw" : "";
        if (ownerOutcome == EPBGameResult::Won) result = mine ? "Win" : "Lose";
        if (ownerOutcome == EPBGameResult::Lost) result = mine ? "Lose" : "Win";
        rows.push_back({{"id", std::to_string(id)}, {"score", scores.IsValidIndex(id) ? Nonnegative(scores[id]) : 0},
                        {"result", result}, {"players", std::move(members)}});
    }
    return rows;
}

inline void Archive(APBGameMode& mode, APBGameState& gs, std::uint64_t elapsed) {
    if (archiveStatus.load() != ArchiveStatus::Waiting || !participant || !Room()) return;
    auto* state = static_cast<APBPlayerState*>(participant->state.Object());
    if (!state || state->bIsSpectator || state->bOnlySpectator || state->IsQuitter()) return;
    const auto observed = ReadOutcome(gs, *state);
    const auto outcome = Outcome(observed);
    if (observed == EPBGameResult::Suspend || (!outcome && elapsed < 4000)) return;

    const int score = PlayerScore(*state);
    const int xp = Experience(mode, score);
    auto weapons = WeaponStats(*state);
    auto operators = OperatorStats(*state, score, xp);
    int maxStreak = Nonnegative(state->GetMaxKillStreakCount());
    for (const auto& [role, stats] : participant->roles) {
        maxStreak = (std::max)(maxStreak, stats.streak);
    }
    const int maxDistMeters = Nonnegative(state->GetMaxKillDistance());
    const int maxDistCm = (std::max)(combat.maxKillDistanceCm, maxDistMeters * 100);
    const auto counters = ReadAccuracyCounters(*state);
    spawn::Json data{
        {"score", score}, {"kills", Nonnegative(state->GetKills())}, {"deaths", Nonnegative(state->GetDeaths())},
        {"assists", Nonnegative(state->GetAssist())}, {"xp", xp},
        {"headshots", Nonnegative(state->GetHeadShotCount())}, {"maxKillDistance", maxDistMeters},
        {"maxKillDistanceCm", maxDistCm}, {"maxKillStreak", maxStreak},
        {"shotsFired", counters.shotsFired}, {"shotsHit", counters.shotsHit},
    };
    if (outcome) data["outcome"] = outcome;
    const auto modeName = ModeId(mode);
    if (IsSafeLabel(modeName)) data["modeName"] = modeName;
    auto map = gs.GetCurrentPlayingMapAliasName().ToString();
    if (map.empty() || map == "None") map.assign(Config.MapName.begin(), Config.MapName.end());
    if (IsSafeLabel(map)) data["mapName"] = map;
    if (!operators.empty()) data["operators"] = std::move(operators);
    if (!weapons.empty()) data["weapons"] = std::move(weapons);
    auto teams = Teams(gs, *state);
    if (!teams.empty()) data["teams"] = std::move(teams);
    if (!combat.medals.empty()) data["medals"] = combat.medals;

    archiveStatus.store(ArchiveStatus::Sending);
    archiving.store(true);
    try {
        std::thread([service = *Room(), member = participant->member, data = std::move(data)] {
            auto status = ArchiveStatus::Failed;
            for (int attempt = 0; attempt < 5; ++attempt) {
                try {
                    service.RecordMatchResult(member, data);
                    status = ArchiveStatus::Saved;
                    break;
                } catch (const spawn::RoomHttpStatus& error) {
                    ServerLog("[BRT-POSTMATCH] archive-http-status=" + std::to_string(error.status));
                    if (error.status >= 400 && error.status < 500 && error.status != 409) break;
                } catch (const spawn::Json::exception&) {
                    ServerLog("[BRT-POSTMATCH] archive-invalid-data");
                    break;
                } catch (...) {}
                std::this_thread::sleep_for(std::chrono::milliseconds(200 * (attempt + 1)));
            }
            archiveStatus.store(status);
            archiving.store(false);
            ServerLog(status == ArchiveStatus::Saved ? "[BRT-POSTMATCH] result-archived" : "[BRT-POSTMATCH] result-archive-unavailable");
        }).detach();
    } catch (...) {
        archiving.store(false);
        archiveStatus.store(ArchiveStatus::Failed);
        throw;
    }
}

inline bool Tick(UWorld* world, UNetDriver* driver, bool playedByLauncher) {
    auto* mode = LocalMode(world);
    if (!mode || !driver || driver->World != world || driver->ServerConnection ||
        (world->NetDriver && driver != world->NetDriver)) return false;
    auto* gs = StateFor(*mode);
    if (!gs) return false;
    const auto now = GetTickCount64();
    const auto modeState = mode->GetMatchState().ToString();
    if (modeState == "Aborted") return false;
    const auto stage = ReadStage(*mode, *gs);
    auto* pc = OnlyHuman(*driver);
    const bool inProgress = gs->IsRoundInProgress() || mode->IsRoundInProgress() ||
        (playedByLauncher && modeState == "InProgress");
    const bool ended = match.Observe(inProgress, stage, gs->HasMatchEnded(), now);
    try {
        if (pc) ObserveParticipant(*pc, now);
        if (ended) Archive(*mode, *gs, match.Elapsed(now));
    } catch (...) {
        ServerLog("[BRT-POSTMATCH] result-capture-unavailable");
        archiveStatus.store(ArchiveStatus::Failed);
    }
    if (!ended) return false;

    const auto seconds = [](int n) { return static_cast<std::uint64_t>(std::clamp(n, 0, 120)); };
    const auto presentationMs = 1000 * (seconds(mode->ModeRuleSetting.ShowingMatchResultTime) +
                                        seconds(mode->ModeRuleSetting.MatchEndingTime) + 1);
    const auto status = archiveStatus.load();
    if (pc && match.ShouldFinish(stage, now, presentationMs, status == ArchiveStatus::Saved)) {
        match.NativeExit();
        if (status == ArchiveStatus::Waiting) {
            ServerLog(participant ? "[BRT-POSTMATCH] result-not-ready" : "[BRT-POSTMATCH] owner-unavailable");
        }
        ServerLog("[BRT-POSTMATCH] native-exit-sent");
        sendingExit = true;
        pc->ClientGameHasEnded();
        sendingExit = false;
    }
    return true;
}

} // namespace brt::local_settlement
