#include "../LocalSettlementState.hpp"
#include <cassert>

int main() {
    using namespace brt::local_settlement;

    Match match;
    assert(!match.Observe(true, Stage::Other, false, 100));
    assert(!match.Observe(false, Stage::Other, false, 200));
    assert(!match.ShouldFinish(Stage::Results, 250, 8000, true));
    assert(match.Observe(true, Stage::Results, false, 500));
    assert(match.Observe(false, Stage::Other, false, 600));
    assert(!match.ShouldFinish(Stage::Ending, 700, 8000, true));
    assert(!match.ShouldFinish(Stage::Finished, 800, 8000, false));
    assert(match.ShouldFinish(Stage::Finished, 800, 8000, true));
    assert(match.ShouldFinish(Stage::Other, 8500, 8000, true));
    assert(match.ShouldFinish(Stage::Other, 10500, 8000, false));
    match.NativeExit();
    assert(!match.RequestExit());
    assert(!match.ShouldFinish(Stage::Finished, 10502, 8000, true));

    Match nativeRpc;
    assert(!nativeRpc.Observe(true, Stage::Other, false, 100));
    assert(!nativeRpc.RequestExit());
    nativeRpc.End(110);
    assert(nativeRpc.RequestExit());
    assert(!nativeRpc.ShouldFinish(Stage::Other, 200, 8000, false));
    assert(nativeRpc.ShouldFinish(Stage::Other, 201, 8000, true));

    Match idle;
    assert(!idle.Observe(false, Stage::Finished, true, 500));
    assert(!idle.RequestExit());
    assert(!idle.ShouldFinish(Stage::Finished, 100000, 8000, true));

    assert(SanitizeNick(L"Ace,Player:01\n") == "Ace Player 01");
    assert(SanitizeNick(L",::") == "Player");
    assert(SanitizeNick(L"") == "Player");
    assert(SanitizeNick(L"\u8fb9\u5883\U0001f680") == "\xe8\xbe\xb9\xe5\xa2\x83\xf0\x9f\x9a\x80");
    assert(SanitizeNick(std::wstring(63, L'a') + L"\u8fb9") == std::string(63, 'a'));

    assert(OperatorFromWeaponId("SNIPER_GSW-PSR") == "SNIPER");
    assert(OperatorFromWeaponId("GSW-AR") == "");

    CombatStats stats;
    // Live InformAboutKill reports unscoped GSW-AR while StatWeaponKillArray reports PEACE_GSW-AR (or vice versa):
    // MergeWeaponFloor deduplicates by BaseWeaponId so kills are never double-counted.
    stats.RecordKill("GSW-AR", "PEACE", true, true, 9912.4f);
    assert(stats.maxKillDistanceCm == 9912);
    stats.RecordKill("PEACE_GSW-AR", "PEACE", false, false, 4200.f);
    assert(stats.maxKillDistanceCm == 9912);
    stats.RecordWeaponShots("GSW-AR", "PEACE", 25, 11);
    stats.MergeWeaponFloor("PEACE_GSW-AR", 2);
    stats.MergeWeaponFloor("GSW-AR", 2);
    assert(stats.weapons["PEACE_GSW-AR"].kills == 2);
    assert(stats.weapons["PEACE_GSW-AR"].headshots == 1);
    assert(stats.weapons["PEACE_GSW-AR"].killsAt50m == 1);
    assert(stats.weapons["PEACE_GSW-AR"].fires == 25);
    assert(stats.weapons["PEACE_GSW-AR"].hits == 11);

    // Additional kills missed by InformAboutKill keep operator scope when present.
    stats.MergeWeaponFloor("PEACE_GSW-P19", 3);
    assert(stats.weapons["PEACE_GSW-P19"].kills == 3);

    stats.RecordMedal("headshot");
    stats.RecordMedal("None");
    stats.RecordMedal("headshot");
    stats.RecordMedal("OneShot");
    assert(stats.medals.size() == 2);
    assert(stats.medals["headshot"] == 2);
    assert(stats.medals["OneShot"] == 1);
    return 0;
}
