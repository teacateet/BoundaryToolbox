#pragma once
#include "TeamSpot.hpp"
#include "SpotWindow.hpp"
#include "../SDK/ProjectBoundary_parameters.hpp"
#include "../Logging/LogManager.h"
#include <algorithm>
#include <vector>
namespace brt::team_spot {
struct Reader { Ref pc, pawn; bool seen=false; };
struct Contact {
    Ref ai, source, target;
    bool sensed=true;
    Window window;
    Time next{};
    std::vector<Reader> readers;
};
inline std::vector<Contact> contacts;
inline Ref room;
inline bool announced[4]{};
inline void Log(unsigned i, const char* stage) {
    if (!announced[i]) { announced[i]=true; ServerLog(std::string("[BRT-BOT-MARK] stage=")+stage); }
}
inline bool ServerRoom(UWorld* w) {
    return Valid(w) && Valid(w->AuthorityGameMode) && w->AuthorityGameMode->IsA(APBGameMode::StaticClass()) &&
        Pve(w->AuthorityGameMode->Class->GetName()) && Valid(w->NetDriver) && w->NetDriver->World==w &&
        !w->NetDriver->ServerConnection && Valid(w->GameState) && w->GameState->IsA(APBGameState::StaticClass()) &&
        static_cast<APBGameState*>(w->GameState)->IsRoundInProgress();
}
inline void BindRoom(UWorld* w) {
    if (room.Get<UWorld>()==w) return;
    contacts.clear(); room=Ref(w); for(auto& n:announced)n=false;
}
inline void Perception(UObject* obj, const std::string& event, void* args) {
    if (event!="Function ProjectBoundary.PBAIController.OnAITargetPerceptionUpdated" || !args || !Valid(obj) ||
        !obj->IsA(APBAIController::StaticClass())) return;
    auto* w=UWorld::GetWorld();
    auto* ai=static_cast<APBAIController*>(obj);
    if (!ServerRoom(w) || !ai->HasAuthority() || UGameplayStatics::GetGameState(ai)!=w->GameState) return;
    auto* ev=static_cast<Params::PBAIController_OnAITargetPerceptionUpdated*>(args);
    if (!Valid(ev->Actor) || !ev->Actor->IsA(APBCharacter::StaticClass()) ||
        UAIPerceptionSystem::GetSenseClassForStimulus(w,ev->Stimulus).Get()!=UAISense_Sight::StaticClass()) return;
    BindRoom(w);
    auto* target=static_cast<APBCharacter*>(ev->Actor);
    auto it=std::find_if(contacts.begin(),contacts.end(),[&](const auto& c){return c.ai.template Get<APBAIController>()==ai &&
        c.target.template Get<APBCharacter>()==target;});
    if (!ev->Stimulus.bSuccessfullySensed) {
        if (it!=contacts.end()) {it->sensed=false; it->window={};}
        return;
    }
    auto* base=ai->K2_GetPawn();
    if (!Valid(base) || !base->IsA(APBCharacter::StaticClass())) return;
    auto* source=static_cast<APBCharacter*>(base);
    if (!Living(source) || !source->PBPlayerState->bIsABot || !Living(target) || source->GetController()!=ai ||
        !Team(source->PBPlayerState,target->PBPlayerState,ETeamAttitude::Hostile)) return;
    Log(0,"native-sight");
    if (it!=contacts.end()) {if (it->source.Get<APBCharacter>()==source) it->sensed=true; return;}
    if (contacts.size()<128) contacts.push_back({Ref(ai),Ref(source),Ref(target)});
}
inline APBCharacter* ReaderPawn(APlayerController* pc, UNetConnection* conn, UWorld* w) {
    if (!Valid(pc) || !Valid(conn) || pc->Player!=conn || conn->PlayerController!=pc ||
        !pc->IsA(APBPlayerController::StaticClass()) || UGameplayStatics::GetGameState(pc)!=w->GameState ||
        !Valid(pc->PlayerState) || pc->PlayerState->bIsInactive || pc->PlayerState->bIsABot ||
        pc->PlayerState->bIsSpectator || pc->PlayerState->bOnlySpectator) return nullptr;
    auto* base=pc->K2_GetPawn();
    if (!Valid(base) || !base->IsA(APBCharacter::StaticClass())) return nullptr;
    auto* pawn=static_cast<APBCharacter*>(base);
    return Living(pawn) && pawn->GetController()==pc && pawn->PBPlayerState==pc->PlayerState ? pawn : nullptr;
}
inline void Tick(UWorld* w) {
    static Time next{};
    const auto now=Clock::now();
    if (now<next) return;
    next=now+std::chrono::milliseconds(100);
    if (!ServerRoom(w)) {contacts.clear();room={};return;}
    BindRoom(w);
    if (w->NetDriver->ClientConnections.Num()>64) {contacts.clear();return;}
    static const auto key=UKismetStringLibrary::Conv_StringToName(L"TargetActor");
    const double t=std::chrono::duration<double>(now.time_since_epoch()).count();
    for (auto& c:contacts) {
        auto* ai=c.ai.Get<APBAIController>();auto* src=c.source.Get<APBCharacter>();auto* dst=c.target.Get<APBCharacter>();
        const bool alive=ai && Living(src) && Living(dst) && ai->K2_GetPawn()==src && src->GetController()==ai &&
            src->PBPlayerState->bIsABot && Team(src->PBPlayerState,dst->PBPlayerState,ETeamAttitude::Hostile);
        if (!alive) c.sensed=false;
        const bool sight=c.sensed && Valid(ai->Blackboard) && ai->Blackboard->GetValueAsObject(key)==dst &&
            Valid(dst->MarkableComponent) && dst->MarkableComponent->GetOwner()==dst && !dst->MarkableComponent->bInSmokeObscuringZone &&
            Valid(src->VisionMarkingComponent) && ai->LineOfSightTo(dst,{},false);
        const bool publish=c.window.Step(t,sight ? src->VisionMarkingComponent->VisionMarkingTime : 0,sight);
        if (publish) Log(1,"sustained-current-target");
        const bool refresh=now>=c.next;
        for (auto& r:c.readers) r.seen=false;
        for (auto* conn:w->NetDriver->ClientConnections) {
            auto* pc=Valid(conn)?conn->PlayerController:nullptr;
            auto* player=ReaderPawn(pc,conn,w);
            if (!player || !Valid(src) || !Valid(dst) || !Team(player->PBPlayerState,src->PBPlayerState,ETeamAttitude::Friendly) ||
                !Team(player->PBPlayerState,dst->PBPlayerState,ETeamAttitude::Hostile)) continue;
            auto r=std::find_if(c.readers.begin(),c.readers.end(),[&](const auto& v){return v.pc.template Get<APlayerController>()==pc &&
                v.pawn.template Get<APBCharacter>()==player;});
            if (publish) {
                if (r==c.readers.end() || refresh) {
                    // 两个可靠 RPC 走同一所属控制器通道；序号防止未解析的对象引用与另一条位置配对。
                    static unsigned sequence{};
                    const int op=showBase|static_cast<int>((++sequence)&0xffff);
                    const auto pos=dst->K2_GetActorLocation();
                    wchar_t text[160]{};
                    if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z) ||
                        swprintf_s(text,L"%d %.3f %.3f %.3f",op,pos.X,pos.Y,pos.Z)<=0) continue;
                    pc->ClientReceiveLocalizedMessage(ULocalMessage::StaticClass(),op,src->PBPlayerState,player->PBPlayerState,dst);
                    pc->ClientMessage(FString(text),PositionTag(),0);
                    Log(2,"sent-to-teammate");
                }
                if (r==c.readers.end()) c.readers.push_back({Ref(pc),Ref(player),true}); else r->seen=true;
            } else if (r!=c.readers.end()) {
                pc->ClientReceiveLocalizedMessage(ULocalMessage::StaticClass(),clear,src->PBPlayerState,player->PBPlayerState,dst);
                Log(3,"withdrawn");
            }
        }
        std::erase_if(c.readers,[](const Reader& r){return !r.seen;});
        if (publish && refresh) c.next=now+std::chrono::milliseconds(400);
    }
    std::erase_if(contacts,[](const Contact& c){return !c.sensed;});
}
}
