#include "../NewItemQuery.hpp"
#include <array>
#include <cassert>
#include <vector>

struct Name {
    std::int32_t ComparisonIndex;
    std::uint32_t Number;
};

struct Item {
    Name ID;
    bool bIsNew;
};

int main() {
    constexpr Name part{42, 1}, paint{42, 2}, ornament{42 + 32768, 1};
    const auto check = [&](const std::vector<Item>& items) {
        brt::local_settlement::NewItemQuery query;
        query.Add(std::array{part, paint});
        query.Add(std::array{paint, ornament});
        return query.AnyNew(items);
    };

    assert(!check({}));
    assert(!check({{{42, 0}, true}, {{42 + 65536, 1}, true}}));
    assert(!check({{part, false}, {part, true}}));
    assert(check({{part, true}, {part, false}}));
    std::vector<Item> items(40000, {{10, 0}, true});
    items.push_back({part, false});
    items.push_back({paint, true});
    assert(check(items));
    items.back().bIsNew = false;
    assert(!check(items));
    items.push_back({ornament, true});
    assert(check(items));
}
