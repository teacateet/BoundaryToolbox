#pragma once

#include <bitset>
#include <cstdint>
#include <unordered_set>

namespace brt::local_settlement {

// One query per customization entry. Never cache a player's read state across hovers.
class NewItemQuery {
    std::unordered_set<std::uint64_t> pending;
    // Most inventory IDs aren't candidates. Skip the hash table for those misses.
    std::bitset<32768> possible;

    static std::uint64_t Key(const auto& id) {
        return (std::uint64_t{id.Number} << 32) | static_cast<std::uint32_t>(id.ComparisonIndex);
    }

public:
    void Add(const auto& ids) {
        for (const auto& id : ids) {
            const auto key = Key(id);
            possible[key % possible.size()] = true;
            pending.insert(key);
        }
    }

    bool AnyNew(const auto& inventory) {
        // The native search reads the first matching entry, even if an old save
        // contains multiple copies. Always compare both halves of the FName.
        for (const auto& item : inventory) {
            const auto key = Key(item.ID);
            if (!possible[key % possible.size()] || !pending.erase(key)) continue;
            if (item.bIsNew) return true;
            if (pending.empty()) break;
        }
        return false;
    }
};

} // namespace brt::local_settlement
