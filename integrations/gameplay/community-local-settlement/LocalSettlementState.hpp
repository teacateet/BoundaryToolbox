#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace brt::local_settlement {

enum class Stage { Other, Results, Ending, Finished };

constexpr Stage NativeStage(std::string_view state) {
    if (state == "ShowingMatchResult") return Stage::Results;
    if (state == "MatchEnding") return Stage::Ending;
    if (state == "WaitingToEndGame") return Stage::Finished;
    return Stage::Other;
}

class Match {
    bool played_ = false;
    std::uint64_t ended_ = 0;
    bool exitRequested_ = false;
    bool exitSent_ = false;

public:
    bool Observe(bool inProgress, Stage stage, bool engineEnded, std::uint64_t now) {
        played_ |= inProgress && stage == Stage::Other;
        if (engineEnded || stage != Stage::Other) End(now);
        return Ended();
    }

    void End(std::uint64_t now) {
        if (played_ && !ended_) ended_ = now;
    }

    bool Played() const { return played_; }
    bool Ended() const { return ended_ != 0; }
    std::uint64_t Elapsed(std::uint64_t now) const { return Ended() ? now - ended_ : 0; }
    bool RequestExit() {
        if (!Ended() || exitSent_) return false;
        exitRequested_ = true;
        return true;
    }
    void NativeExit() { exitSent_ = true; }
    bool ExitSent() const { return exitSent_; }

    bool ShouldFinish(Stage stage, std::uint64_t now, std::uint64_t presentationMs, bool archived) const {
        const auto elapsed = Elapsed(now);
        return Ended() && !exitSent_ && (archived || elapsed >= 10000) &&
            (exitRequested_ || stage == Stage::Finished || elapsed >= presentationMs);
    }
};

inline std::string UpperAscii(std::string_view raw) {
    std::string out(raw);
    for (char& ch : out) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline bool IsKnownOperator(std::string_view raw) {
    const std::string up = UpperAscii(raw);
    return up == "PEACE" || up == "PROBE" || up == "FIXER" ||
           up == "SNIPER" || up == "FORT" || up == "SPIKE";
}

inline std::string OperatorFromWeaponId(std::string_view id) {
    const auto pos = id.find('_');
    if (pos != std::string_view::npos && pos > 0 && IsKnownOperator(id.substr(0, pos))) {
        return UpperAscii(id.substr(0, pos));
    }
    return {};
}

inline std::string BaseWeaponId(std::string_view id) {
    const auto pos = id.find('_');
    if (pos != std::string_view::npos && pos > 0 && IsKnownOperator(id.substr(0, pos))) {
        return std::string(id.substr(pos + 1));
    }
    return std::string(id);
}

inline std::string ScopedWeaponId(std::string_view id, std::string_view role) {
    const auto pos = id.find('_');
    if (pos != std::string_view::npos && pos > 0 && IsKnownOperator(id.substr(0, pos))) {
        return UpperAscii(id.substr(0, pos)) + "_" + std::string(id.substr(pos + 1));
    }
    if (IsKnownOperator(role)) {
        return UpperAscii(role) + "_" + std::string(id);
    }
    return std::string(id);
}

inline bool IsSafeId(std::string_view id) {
    if (id.empty() || id.size() > 160) return false;
    for (unsigned char ch : id) {
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                        (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
        if (!ok) return false;
    }
    return true;
}

inline bool IsSafeLabel(std::string_view label) {
    if (label.empty() || label.size() > 64) return false;
    for (unsigned char ch : label) {
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                        (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-' || ch == ' ';
        if (!ok) return false;
    }
    return true;
}

inline std::string SanitizeNick(std::wstring_view raw) {
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        std::uint32_t ch = static_cast<std::uint32_t>(raw[i]);
        if (ch >= 0xd800 && ch <= 0xdbff && i + 1 < raw.size() &&
            raw[i + 1] >= 0xdc00 && raw[i + 1] <= 0xdfff) {
            ch = 0x10000 + ((ch - 0xd800) << 10) + (raw[++i] - 0xdc00);
        }
        if ((ch >= 0xd800 && ch <= 0xdfff) || ch > 0x10ffff) ch = 0xfffd;
        if (ch == ',' || ch == ':' || ch <= 0x20 || ch == 0x7f || ch == 0x2028 || ch == 0x2029) {
            if (!out.empty() && out.back() != ' ' && out.size() < 64) out.push_back(' ');
            continue;
        }
        const std::size_t n = ch <= 0x7f ? 1 : ch <= 0x7ff ? 2 : ch <= 0xffff ? 3 : 4;
        if (out.size() + n > 64) break;
        if (n == 1) {
            out.push_back(static_cast<char>(ch));
        } else {
            const unsigned prefix = n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0;
            out.push_back(static_cast<char>(prefix | (ch >> (6 * (n - 1)))));
            for (std::size_t byte = n - 1; byte > 0; --byte) {
                out.push_back(static_cast<char>(0x80 | ((ch >> (6 * (byte - 1))) & 0x3f)));
            }
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? std::string("Player") : out;
}

struct WeaponStat {
    int kills = 0;
    int headshots = 0;
    int killsAt50m = 0;
    int ironSightKills = 0;
    int fires = 0;
    int hits = 0;
    int damage = 0;
};

class CombatStats {
public:
    std::map<std::string, WeaponStat> weapons;
    std::map<std::string, int> medals;
    int maxKillDistanceCm = 0;

    void RecordKill(std::string_view itemId, std::string_view role, bool headshot,
                    bool at50m = false, float distanceCm = 0.f) {
        if (distanceCm > 0.f) {
            const int cm = static_cast<int>(std::lround(distanceCm));
            if (cm > maxKillDistanceCm) maxKillDistanceCm = cm;
        }
        if (itemId.empty() || itemId == "None" || !IsSafeId(itemId)) return;
        const std::string key = ScopedWeaponId(itemId, role);
        auto& entry = weapons[key];
        entry.kills++;
        if (headshot) entry.headshots++;
        if (at50m || distanceCm >= 5000.f) entry.killsAt50m++;
    }

    void RecordWeaponShots(std::string_view itemId, std::string_view role, int deltaFires, int deltaHits) {
        if (itemId.empty() || itemId == "None" || !IsSafeId(itemId)) return;
        if (deltaFires <= 0 && deltaHits <= 0) return;
        const std::string key = ScopedWeaponId(itemId, role);
        auto& entry = weapons[key];
        if (deltaFires > 0) entry.fires += deltaFires;
        if (deltaHits > 0) entry.hits += deltaHits;
    }

    void RecordMedal(std::string_view medalId) {
        if (!medalId.empty() && medalId != "None" && IsSafeId(medalId)) {
            medals[std::string(medalId)]++;
        }
    }

    void MergeWeaponFloor(std::string_view itemId, int floorKills, std::string_view role = {}) {
        if (itemId.empty() || itemId == "None" || floorKills <= 0) return;
        const std::string scoped = ScopedWeaponId(itemId, role);
        const std::string base = UpperAscii(BaseWeaponId(scoped));
        if (base.empty() || base == "NONE" || !IsSafeId(scoped)) return;
        int existing = 0;
        for (const auto& [k, v] : weapons) {
            if (UpperAscii(BaseWeaponId(k)) == base) existing += v.kills;
        }
        if (floorKills > existing) {
            weapons[scoped].kills += floorKills - existing;
        }
    }
};

} // namespace brt::local_settlement
