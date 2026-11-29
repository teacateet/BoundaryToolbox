#include "TrialReply.hpp"
#include <cassert>
using namespace brt::spawn;
Json WeaponRow(const char* id){
    Json slots=Json::array(),parts=Json::array();
    for(int i=1;i<=10;++i){slots.push_back(i);parts.push_back({{"WeaponPartID","None"},{"WeaponPartSkinID","None"},{"WeaponPartSpecialSkinID","None"},{"WeaponPartSkinPaintingID","None"},{"ArchiveOrnament","None"}});}
    return {{"WeaponID",id},{"OrnamentID","None"},{"ArchiveAppearance",{{"SkinItem","None"},{"PaintItem","None"},{"SpecialSlot","None"},{"Ornament","None"}}},{"WeaponPartSlotTypeArray",slots},{"WeaponPartConfigs",parts}};
}
int main(){
    Member me{"room","link","owner"};Selection born{"SNIPER","SNIPER_A","SNIPER_B"};
    Json j={{"version",1},{"roomId","room"},{"connectionId","link"},{"authenticatedSteamId","owner"},{"life",4},{"useTrialSlots",true},
    {"trialSlots",{{"primary","SNIPER_RU-PTRD"},{"secondary","SNIPER_RU-TP82"}}},{"loadout",{{"CharacterID","SNIPER"},
    {"FirstWeaponPartData",WeaponRow("SNIPER_RU-PTRD")},{"SecondWeaponPartData",WeaponRow("SNIPER_RU-TP82")}}}};
    auto ok=[&](const Json& doc){return brt::trial_birth::Read(doc.dump(),me,4,born).valid;};
    assert(ok(j));for(auto k:{"roomId","connectionId","authenticatedSteamId","life","version","useTrialSlots"}){auto bad=j;bad[k]="wrong";assert(!ok(bad));}
    auto wrong=j;wrong["loadout"]["FirstWeaponPartData"]["WeaponID"]="SNIPER_A";assert(!ok(wrong));
    wrong=j;wrong["trialSlots"]["extra"]=true;assert(!ok(wrong));wrong=j;wrong["loadout"]["CharacterID"]="PEACE";assert(!ok(wrong));
    j["trialSlots"]={{"secondary","PEACE_RU-TP82"}};born={"PEACE","PEACE_A","PEACE_B"};
    j["loadout"]={{"CharacterID","PEACE"},{"FirstWeaponPartData",WeaponRow("PEACE_A")},{"SecondWeaponPartData",WeaponRow("PEACE_RU-TP82")}};
    assert(ok(j));born.primary="PEACE_C";assert(!ok(j));born.secondary="None";assert(!ok(j));
    j.erase("useTrialSlots");assert(!ok(j));j.erase("trialSlots");assert(!brt::trial_birth::Read(j.dump(),me,4,born).claimed);
}
