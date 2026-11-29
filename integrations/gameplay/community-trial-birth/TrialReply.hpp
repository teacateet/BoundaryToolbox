#pragma once
#include "SpawnConsumer.hpp"

namespace brt::trial_birth {
struct Trial { bool claimed{}, valid{}; std::array<std::string,2> ids{}; };
inline Trial Read(std::string_view bytes,const brt::spawn::Member& member,uint64_t request,const brt::spawn::Selection& born){
    using namespace brt::spawn; Trial t;
    if(bytes.size()>131072){t.claimed=true;return t;}
    const auto j=Json::parse(bytes.begin(),bytes.end(),nullptr,false);
    if(!j.is_object() || (!j.contains("useTrialSlots") && !j.contains("trialSlots")))return t;
    t.claimed=true;
    try {
        if(j.at("useTrialSlots")!=true || j.at("version")!=1 || j.at("roomId")!=member.room ||
           j.at("authenticatedSteamId")!=member.steam || j.at("connectionId")!=member.connection ||
           !j.at("life").is_number_unsigned() || j.at("life").get<uint64_t>()!=request)return t;
        const auto& slots=j.at("trialSlots");const auto& data=j.at("loadout");
        if(!slots.is_object() || data.at("CharacterID")!=born.role || born.primary==None || born.secondary==None)return t;
        if(born.role=="SNIPER"){t.ids={"SNIPER_RU-PTRD","SNIPER_RU-TP82"};if(slots.size()!=2 || slots.at("primary")!=t.ids[0])return t;}
        else if(born.role=="PEACE"){t.ids[1]="PEACE_RU-TP82";if(slots.size()!=1)return t;}
        else return t;
        if(slots.at("secondary")!=t.ids[1])return t;
        ReadWeapon(data.at("FirstWeaponPartData"),t.ids[0].empty()?born.primary:t.ids[0]);
        ReadWeapon(data.at("SecondWeaponPartData"),t.ids[1]);
        t.valid=true;
    } catch(...) {}
    return t;
}
}
