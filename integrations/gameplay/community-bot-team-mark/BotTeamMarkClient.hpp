#pragma once
#include "TeamSpot.hpp"
#include "../SDK/Engine_parameters.hpp"
#pragma push_macro("GetCommandLine")
#undef GetCommandLine
#include "../Client/MarkedHeadRadar.hpp"
#pragma pop_macro("GetCommandLine")
namespace brt::team_spot {
struct Mark {
    Ref owner,pawn,source,target;
    FVector snapshot{};
    Time expires{};
    int token{};
    bool ready=false;
};
inline std::vector<Mark> inbox;
inline void Paint(BrtHeadRadar::View& view, APBCharacter* actor, APlayerController* pc,
    BrtHeadRadar::Hud* hud, const BrtHeadRadar::RadarPlane& plane) {
    const auto now=Clock::now();
    std::erase_if(inbox,[&](const Mark& m){
        auto* source=m.source.Get<APBPlayerState>();auto* dst=m.target.Get<APBCharacter>();
        if (now>=m.expires || m.pawn.Get<APBCharacter>()!=actor || m.owner.Get<APlayerController>()!=pc ||
            !Living(actor) || !Living(dst) || !Valid(source) || !source->bIsABot || source->bIsInactive ||
            !Team(actor->PBPlayerState,source,ETeamAttitude::Friendly) ||
            !Team(actor->PBPlayerState,dst->PBPlayerState,ETeamAttitude::Hostile)) return true;
        if (!m.ready) return false;
        auto* key=dst->MarkableComponent;
        if (!Valid(key) || key->GetOwner()!=dst || key->MarkableType!=EPBMarkableType::Character) return true;
        // 使用上次有权收到报点时记录的位置；不追踪两个报点之间的移动。
        if(auto info=BrtHeadRadar::CaptureAt(hud,m.snapshot,EPBCamp::Enemy,key,plane,actor))
            if(view.Draw(hud,pc,key,*info,actor)) BrtUiJournal::Note(actor,BrtUiJournal::Stage::FriendlyBotDot);
        return false;
    });
}
inline bool Receive(UObject* obj, const std::string& event, void* args) {
    const bool pos=event=="Function Engine.PlayerController.ClientMessage";
    if (!args || (!pos && event!="Function Engine.PlayerController.ClientReceiveLocalizedMessage")) return false;
    const auto* point=pos?static_cast<Params::PlayerController_ClientMessage*>(args):nullptr;
    auto* msg=pos?nullptr:static_cast<Params::PlayerController_ClientReceiveLocalizedMessage*>(args);
    if ((pos && point->Type!=PositionTag()) || (!pos && (msg->Message.Get()!=ULocalMessage::StaticClass() ||
        (!IsShow(msg->Switch) && msg->Switch!=clear)))) return false;
    auto* w=UWorld::GetWorld();
    auto* conn=Valid(w) && Valid(w->NetDriver)?w->NetDriver->ServerConnection:nullptr;
    if (!Valid(conn) || w->AuthorityGameMode || !Valid(obj) || conn->PlayerController!=obj ||
        !obj->IsA(APBPlayerController::StaticClass()) || !Valid(w->GameState) || !w->GameState->GameModeClass.Get() ||
        !Pve(w->GameState->GameModeClass->GetName())) return true;
    auto* pc=static_cast<APlayerController*>(obj);
    auto* base=pc->K2_GetPawn();
    if (!pc->IsLocalPlayerController() || !Valid(base) || !base->IsA(APBCharacter::StaticClass())) return true;
    auto* pawn=static_cast<APBCharacter*>(base);
    if (!BrtHeadRadar::InScope(pawn) || pawn->GetController()!=pc || pawn->PBPlayerState!=pc->PlayerState) return true;
    const auto now=Clock::now();
    if (pos) {
        int token{}; FVector at{}; wchar_t extra{};
        const auto s=point->S.ToWString();
        if (s.size()>160 || swscanf_s(s.c_str(),L"%d %f %f %f %lc",&token,&at.X,&at.Y,&at.Z,&extra,1u)!=4 ||
            !std::isfinite(at.X) || !std::isfinite(at.Y) || !std::isfinite(at.Z)) return true;
        for (auto& m:inbox) if (!m.ready && m.token==token && m.expires>now && m.owner.Get<APlayerController>()==pc &&
            m.pawn.Get<APBCharacter>()==pawn) {
            m.snapshot=at; m.ready=true;
            BrtUiJournal::Note(pawn,BrtUiJournal::Stage::TeamSpotReceived);
            break;
        }
        return true;
    }
    if (msg->RelatedPlayerState_2!=pc->PlayerState || !Valid(msg->RelatedPlayerState_1) ||
        !msg->RelatedPlayerState_1->IsA(APBPlayerState::StaticClass()) || !Valid(msg->OptionalObject) ||
        !msg->OptionalObject->IsA(APBCharacter::StaticClass())) return true;
    auto* src=static_cast<APBPlayerState*>(msg->RelatedPlayerState_1);
    auto* dst=static_cast<APBCharacter*>(msg->OptionalObject);
    std::erase_if(inbox,[&](Mark& m){
        if (now>=m.expires || m.owner.Get<APlayerController>()!=pc || m.pawn.Get<APBCharacter>()!=pawn) return true;
        if (m.source.Get<APBPlayerState>()==src) {
            if (msg->Switch==clear) return m.target.Get<APBCharacter>()==dst;
            return true;
        }
        return false;
    });
    if (msg->Switch==clear || !Living(pawn) || !Living(dst) || !src->bIsABot || src->bIsInactive ||
        !Team(pawn->PBPlayerState,src,ETeamAttitude::Friendly) || !Team(pawn->PBPlayerState,dst->PBPlayerState,ETeamAttitude::Hostile) ||
        UGameplayStatics::GetGameState(dst)!=w->GameState || pc->PlayerState->bIsInactive || pc->PlayerState->bIsSpectator ||
        pc->PlayerState->bOnlySpectator || inbox.size()>=32) return true;
    inbox.push_back({Ref(pc),Ref(pawn),Ref(src),Ref(dst),{},now+std::chrono::milliseconds(900),msg->Switch});
    BrtHeadRadar::teamSpotPaint=&Paint;
    return true;
}
}
