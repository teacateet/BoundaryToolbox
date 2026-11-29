#include "../PracticeModes.hpp"
#include <cassert>
int main() {
    using brt::bots::PracticeMode;
    assert(PracticeMode("PBGameMode_Rush_BP_C","PBGameMode_Rush_BP_C"));
    assert(PracticeMode("BP_PBGameMode_GoldenGunRush_C","BP_PBGameMode_GoldenGunRush_C"));
    assert(!PracticeMode("","PBGameMode_Rush_BP_C"));
    assert(!PracticeMode("PBGameMode_Capture_BP_C","PBGameMode_Rush_BP_C"));
    assert(!PracticeMode("Unknown_C","Unknown_C"));
}
