#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>

namespace brt::local_settlement {

struct ProcessEventFingerprint {
    static constexpr std::size_t kMaxOuterDepth = 8;

    std::int32_t index = 0;
    std::uint64_t name = 0;
    const void* cls = nullptr;
    std::uint64_t className = 0;
    std::uint8_t outerDepth = 0;
    bool outerOverflow = false;
    std::array<const void*, kMaxOuterDepth> outerPtrs{};
    std::array<std::int32_t, kMaxOuterDepth> outerIndices{};
    std::array<std::uint64_t, kMaxOuterDepth> outerNames{};

    bool operator==(const ProcessEventFingerprint& other) const noexcept {
        if (index != other.index || name != other.name || cls != other.cls ||
            className != other.className || outerDepth != other.outerDepth ||
            outerOverflow != other.outerOverflow) {
            return false;
        }
        for (std::size_t i = 0; i < outerDepth; ++i) {
            if (outerPtrs[i] != other.outerPtrs[i] ||
                outerIndices[i] != other.outerIndices[i] ||
                outerNames[i] != other.outerNames[i]) {
                return false;
            }
        }
        return true;
    }
};

template <typename NameT>
inline std::uint64_t PackName(const NameT& n) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(n.ComparisonIndex)) << 32) |
           static_cast<std::uint64_t>(static_cast<std::uint32_t>(n.Number));
}

template <typename ObjectT>
inline ProcessEventFingerprint CaptureFingerprint(const ObjectT* function) noexcept {
    ProcessEventFingerprint fp{};
    if (!function) {
        return fp;
    }

    fp.index = function->Index;
    fp.name = PackName(function->Name);
    fp.cls = function->Class;
    fp.className = function->Class ? PackName(function->Class->Name) : 0;

    const auto* outer = static_cast<const decltype(function->Outer)>(function->Outer);
    while (outer) {
        if (fp.outerDepth >= ProcessEventFingerprint::kMaxOuterDepth) {
            fp.outerOverflow = true;
            break;
        }
        const std::size_t idx = fp.outerDepth;
        fp.outerPtrs[idx] = outer;
        fp.outerIndices[idx] = outer->Index;
        fp.outerNames[idx] = PackName(outer->Name);
        ++fp.outerDepth;
        outer = outer->Outer;
    }

    return fp;
}

template <typename InfoT>
class ProcessEventCache {
  public:
    template <typename ObjectT, typename BuildFn>
    const InfoT& Get(ObjectT* function, BuildFn&& build) {
        if (!function) {
            return empty_;
        }

        const auto fp = CaptureFingerprint(function);
        auto it = entries_.find(function);
        if (it != entries_.end()) {
            if (!fp.outerOverflow && it->second.fingerprint == fp) {
                return it->second.info;
            }
            InfoT fresh = build(function);
            if (!fp.outerOverflow || it->second.info.FullName != fresh.FullName) {
                it->second.fingerprint = fp;
                it->second.info = std::move(fresh);
            }
            return it->second.info;
        }

        auto inserted = entries_.emplace(function, Entry{fp, build(function)});
        return inserted.first->second.info;
    }

  private:
    struct Entry {
        ProcessEventFingerprint fingerprint;
        InfoT info;
    };

    std::unordered_map<const void*, Entry> entries_;
    InfoT empty_{};
};

} // namespace brt::local_settlement
