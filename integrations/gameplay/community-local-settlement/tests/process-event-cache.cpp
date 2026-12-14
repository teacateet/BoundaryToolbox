#include "../ProcessEventCache.hpp"
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {

struct FakeName {
    std::int32_t ComparisonIndex = 0;
    std::uint32_t Number = 0;
};

struct FakeClass {
    FakeName Name{};
};

struct FakeObject {
    std::int32_t Index = 0;
    FakeClass* Class = nullptr;
    FakeName Name{};
    FakeObject* Outer = nullptr;
};

struct FakeInfo {
    std::string FullName;
    int ServerKind = 0;
    int ClientKind = 0;
};

} // namespace

int main() {
    using brt::local_settlement::ProcessEventCache;

    FakeClass fnClass{{10, 0}};
    FakeClass fnClass2{{11, 0}};
    FakeClass pkgClass{{12, 0}};
    FakeClass clsClass{{13, 0}};

    ProcessEventCache<FakeInfo> cache;
    int buildCount = 0;

    auto makeBuilder = [&](std::string& nextName) {
        return [&](FakeObject*) {
            ++buildCount;
            return FakeInfo{nextName, 1, 2};
        };
    };

    // 1. nullptr returns empty info without calling build.
    std::string currentName = "unused";
    const FakeInfo& nullInfo = cache.Get(static_cast<FakeObject*>(nullptr), makeBuilder(currentName));
    assert(nullInfo.FullName.empty());
    assert(buildCount == 0);

    // 2. Repeated lookups on unchanged UFunction hit cache and preserve reference.
    FakeObject pkg{1, &pkgClass, {100, 0}, nullptr};
    FakeObject outerCls{2, &clsClass, {200, 0}, &pkg};
    FakeObject fn{3, &fnClass, {300, 0}, &outerCls};

    currentName = "Function UMG_CustomizeWidget.UMG_CustomizeWidget_C.K2_OnEquipComplete";
    const FakeInfo& first = cache.Get(&fn, makeBuilder(currentName));
    assert(first.FullName == currentName);
    assert(buildCount == 1);

    const FakeInfo& second = cache.Get(&fn, makeBuilder(currentName));
    assert(&second == &first);
    assert(buildCount == 1);

    // 3a. Exact crash ABA reuse: same address, different Index + Name + Outer.
    FakeObject pkgNew{10, &pkgClass, {101, 0}, nullptr};
    FakeObject outerNew{20, &clsClass, {201, 0}, &pkgNew};
    fn.Index = 99;
    fn.Name = {301, 0};
    fn.Outer = &outerNew;
    currentName = "Function UMG_Panel_SlotList_Character.UMG_Panel_SlotList_Character_C.K2_OnRefreshSlotList";
    const FakeInfo& abaDiffIdx = cache.Get(&fn, makeBuilder(currentName));
    assert(abaDiffIdx.FullName == currentName);
    assert(buildCount == 2);

    // 3b. ABA reuse with IDENTICAL Index and Outer pointer, only Name changes.
    fn.Name = {302, 0};
    currentName = "Function UMG_Panel_SlotList_Character.UMG_Panel_SlotList_Character_C.OtherFunc";
    const FakeInfo& abaSameIdx = cache.Get(&fn, makeBuilder(currentName));
    assert(abaSameIdx.FullName == currentName);
    assert(buildCount == 3);

    // 4. Outer-chain ABA reuse: same &fn, Index, Name, Outer pointer; Outer->Name or Outer->Outer->Name changes.
    outerNew.Name = {202, 0};
    currentName = "Function UMG_Panel_SlotList_Character.ReusedClass_C.OtherFunc";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 4);

    pkgNew.Name = {102, 0};
    currentName = "Function ReusedPkg.ReusedClass_C.OtherFunc";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 5);

    // 5. FName::Number change only.
    fn.Name.Number = 7;
    currentName = "Function ReusedPkg.ReusedClass_C.OtherFunc_6";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 6);

    // 6. Class pointer or Class->Name change (including nullptr Class).
    fnClass2.Name = {11, 0};
    fn.Class = &fnClass2;
    currentName = "DelegateFunction ReusedPkg.ReusedClass_C.OtherFunc_6";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 7);

    fnClass2.Name = {19, 0};
    currentName = "SparseDelegateFunction ReusedPkg.ReusedClass_C.OtherFunc_6";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 8);

    fn.Class = nullptr;
    currentName = "NullClass ReusedPkg.ReusedClass_C.OtherFunc_6";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(buildCount == 9);

    // 7. Re-entrancy and reference stability across unordered_map rehash and other key mutations.
    FakeObject stableFn{500, &fnClass, {501, 0}, &outerCls};
    std::string stableName = "Function Outer.Frame.Stable";
    const FakeInfo& outerRef = cache.Get(&stableFn, makeBuilder(stableName));
    assert(buildCount == 10);

    std::vector<FakeObject> flood(1000);
    for (int i = 0; i < 1000; ++i) {
        flood[i] = FakeObject{1000 + i, &fnClass, {1000 + i, 0}, &outerCls};
        std::string n = "Function Flood.C.F" + std::to_string(i);
        assert(cache.Get(&flood[i], makeBuilder(n)).FullName == n);
    }
    fn.Name = {999, 0};
    currentName = "Function Reused.Mutated.Other";
    assert(cache.Get(&fn, makeBuilder(currentName)).FullName == currentName);
    assert(outerRef.FullName == "Function Outer.Frame.Stable");

    // 8. Deep outer chain (> 8) and cyclic outer safety.
    std::vector<FakeObject> chain(10);
    for (int i = 9; i >= 0; --i) {
        chain[i].Index = 2000 + i;
        chain[i].Class = &clsClass;
        chain[i].Name = {2000 + i, 0};
        chain[i].Outer = (i == 9) ? nullptr : &chain[i + 1];
    }
    FakeObject deepFn{2010, &fnClass, {2010, 0}, &chain[0]};
    std::string deepName = "Function Deep9.Deep8.DeepFn";
    const FakeInfo& deepRef = cache.Get(&deepFn, makeBuilder(deepName));
    const char* deepDataPtr = deepRef.FullName.data();
    int beforeOverflowCalls = buildCount;
    // Unchanged deep chain should not clobber/reallocate deepRef.FullName.
    const FakeInfo& deepRef2 = cache.Get(&deepFn, makeBuilder(deepName));
    assert(&deepRef2 == &deepRef);
    assert(deepRef.FullName.data() == deepDataPtr);
    assert(buildCount == beforeOverflowCalls + 1);

    // Changing the 10th outer still refreshes when FullName changes.
    chain[9].Name = {2999, 0};
    deepName = "Function Deep9Changed.Deep8.DeepFn";
    assert(cache.Get(&deepFn, makeBuilder(deepName)).FullName == deepName);

    // Cyclic outer pointer terminates safely.
    FakeObject cycA{3000, &clsClass, {3000, 0}, nullptr};
    FakeObject cycB{3001, &clsClass, {3001, 0}, &cycA};
    cycA.Outer = &cycB;
    FakeObject cycFn{3002, &fnClass, {3002, 0}, &cycA};
    std::string cycName = "Function Cyclic.Fn";
    assert(cache.Get(&cycFn, makeBuilder(cycName)).FullName == cycName);

    return 0;
}
