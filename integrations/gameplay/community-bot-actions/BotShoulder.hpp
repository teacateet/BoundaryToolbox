#pragma once
#include "../SDK.hpp"
#include "../Logging/LogManager.h"
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <vector>
#include "BotBirthKit.hpp"
#include "BotMedical.hpp"
#include "BotContact.hpp"
#include "BotRoute.hpp"
#include "BotProbeBoundary.hpp"
#include "BotFlank.hpp"
#include "BotAimCorrection.hpp"
#include "PracticeRoster.hpp"
#include "Airlock.hpp"

namespace brt::bot_shoulder {
using namespace SDK;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
struct Identity {
    int index = 0, serial = 0;
    bool operator==(const Identity&) const = default;
};
inline Identity Id(UObject* value) {
    const auto ref = UKismetSystemLibrary::Conv_ObjectToSoftObjectReference(value);
    return {ref.WeakPtr.ObjectIndex, ref.WeakPtr.ObjectSerialNumber};
}
struct Seat {
    Identity ai, pawn, held;
    Time next{}, release{}, seen{}, nextMedical{};
    int ammo = 0;
    bool outfitted = false;
    Time ready[2]{}, nextMotion{}, runSince{}, nextRun{}, hiveDeadline{}, gunQuietAt{};
    Identity preparing{};
    int lastSlot=-1;
    bool startedRun=false, confirmedRun=false;
    Time nextSeek{},sampleMotion{};
    float beforeMotion=0;
    struct AmmoWatch {
        Identity launcher{};
        Time released{};
        int before{}, minimum{}, samples{};
    };
    std::array<AmmoWatch,2> watches{};
    brt::bot_contact::Contact contact{};
    TSoftObjectPtr<UObject> visualCandidate{};
    FVector lastVisualPoint{};
    uint64_t lastVisualActor{};
    Time lastVisualTime{};
    bool engaging{}, shotLogged{}, aimLogged{}, aimRoundsLogged{};
    unsigned aimSequence{};
    Identity aimGun{};
    brt::bot_aim::Correction aimCorrection{};
    Identity hook{};
    Time hookUntil{};
    bool hookLocked=false;
    FVector runOrigin{};
    Time nextPatrol{}, patrolSince{}, hookTracked{}, nextModuleLog{}, idleSince{};
    FVector hookOrigin{}, hookGoal{};
    bool snapObserved=false;
    Time noContactSince{}, nextReconRoute{};
    FVector reconGoal{};
    bool followingMark{};
    Identity patrolWaypoint{}, reportedModule{};
    Time steeringAt{}, steeringUntil{}, nextHatch{};
    FVector steering{};
    bool practiceMoved{};
};
inline bool Valid(UObject* o) { return o && UKismetSystemLibrary::IsValid(o); }
inline bool CanUse(APBLauncher* l) {
    if (!Valid(l) || !l->HasAuthority() || l->Magazine.AmmoInClip <= 0 ||
        l->bIsFiring || l->bPendingFiring ||
        (l->CurrentState != EPBLauncherState::Standby && l->CurrentState != EPBLauncherState::Ready)) return false;
    return brt::bot_pod::Classify(l->Class->GetName())!=brt::bot_pod::Kind::Unsupported;
}
inline bool Friendly(APBPlayerState* a,APBPlayerState* b) {
    if(!Valid(a)||!Valid(b))return false;
    if(a==b)return true;
    const auto own=a->GetGenericTeamId(),other=b->GetGenericTeamId();
    return own.TeamID!=255 && other.TeamID!=255 &&
           UPBGameplayStatics::GetAttitudeByGenericTeamID(own,other)==ETeamAttitude::Friendly;
}
inline float DistanceSq(FVector a,FVector b){
    const auto x=a.X-b.X,y=a.Y-b.Y,z=a.Z-b.Z;
    return x*x+y*y+z*z;
}
inline bool TeamMarks(const TArray<APBPlayerState*>& sources, APBPlayerState* team){
    if(sources.Num()>32)return false;
    for(auto* source:sources)if(Friendly(team,source))return true;
    return false;
}
inline std::optional<FVector> ReconPoint(UWorld* world,APBCharacter* pawn){
    if(pawn->PBPlayerState->GetGenericTeamId().TeamID==255 ||
       !Valid(world->GameState) || world->GameState->PlayerArray.Num()>64)return {};
    const auto from=pawn->K2_GetActorLocation();
    std::optional<FVector> point;
    float best=7000.f*7000.f;
    for(auto* ps:world->GameState->PlayerArray){
        if(!Valid(ps) || !Valid(ps->PawnPrivate) || !ps->PawnPrivate->IsA(APBCharacter::StaticClass()))continue;
        auto* enemy=static_cast<APBCharacter*>(ps->PawnPrivate);
        if(!enemy->IsAlive() || !pawn->IsEnemyForPawn(enemy))continue;
        auto* mark=enemy->MarkableComponent;
        if(!Valid(mark) || !(TeamMarks(mark->SensorMarkCounterArray,pawn->PBPlayerState) ||
           TeamMarks(mark->MarkCounterArray,pawn->PBPlayerState) || TeamMarks(mark->SharedMarkCounterArray,pawn->PBPlayerState)))continue;
        const auto at=enemy->K2_GetActorLocation();
        const auto distance=DistanceSq(at,from);
        if(brt::bot_pod::WorldPoint(at.X,at.Y,at.Z) && distance<best){best=distance;point=at;}
    }
    return point;
}
inline void ApproachMark(APBAIController* ai, APBCharacter* pawn, Seat& slot,
                         const std::optional<FVector>& mark, bool quiet, Time now){
    auto* path=ai->GetPathFollowingComponent();
    const bool ourPath=slot.followingMark && Valid(path) && ai->GetMoveStatus()==EPathFollowingStatus::Moving &&
        DistanceSq(path->GetPathDestination(),slot.reconGoal)<300.f*300.f;
    if(!mark || !quiet || DistanceSq(*mark,pawn->K2_GetActorLocation())<=900.f*900.f){
        if(ourPath)ai->StopMovement();
        slot.followingMark=false;
        return;
    }
    if(now<slot.nextReconRoute || (ourPath && DistanceSq(*mark,slot.reconGoal)<750.f*750.f))return;
    slot.nextReconRoute=now+std::chrono::milliseconds(2100);
    // 只向本次标记的位置寻路，实时目标仍交给原版视认。
    const auto result=ai->MoveToLocation(*mark,800,false,true,false,false,{},true);
    slot.followingMark=result==EPathFollowingRequestResult::RequestSuccessful;
    if(slot.followingMark){
        slot.reconGoal=*mark;
        ServerLog("[BRT-BOT-POD] scouting route accepted");
    }
}
inline bool LockIsEnemy(UPBDynamicMarkableComponent* mark,APBCharacter* pawn,APBAIController* ai) {
    if(!Valid(mark))return false;
    auto* owner=mark->GetOwner();
    if(!Valid(owner)||!owner->IsA(APBCharacter::StaticClass()))return false;
    auto* target=static_cast<APBCharacter*>(owner);
    return target->IsAlive() && pawn->IsEnemyForPawn(target) && ai->LineOfSightTo(target,{},false);
}
inline bool HiveReady(APBLauncher* l,APBCharacter* pawn,APBAIController* ai) {
    if(!l->IsReady() || !l->IsA(APBAutoMissileLauncher::StaticClass()))return false;
    const auto* hive=static_cast<APBAutoMissileLauncher*>(l);
    if(Valid(hive->Target))return LockIsEnemy(hive->Target,pawn,ai);
    if(hive->TargetArray.Num()>0){
        if(hive->TargetArray.Num()>32)return false;
        for(auto* t:hive->TargetArray)if(!LockIsEnemy(t,pawn,ai))return false;
        return true;
    }
    // 群锁要求所有有效锁定对象均为可见活敌人。
    if(hive->HitTargetArray.Num()<1 || hive->HitTargetArray.Num()>32)return false;
    for(auto* t:hive->HitTargetArray)if(!LockIsEnemy(t,pawn,ai))return false;
    return true;
}
inline APBAIController* Defaults(APBAIController* ai) {
    auto* obj=ai->Class->DefaultObject;
    return Valid(obj) && obj->IsDefaultObject() && obj->IsA(APBAIController::StaticClass()) ? static_cast<APBAIController*>(obj) : nullptr;
}
using Roster=std::array<std::array<Identity,3>,2>;
inline int BotTeam(APBAIController* ai) {
    int team=ai->GetGenericTeamId().TeamID;
    if(team!=255)return team;
    auto* ps=ai->PlayerState;
    return Valid(ps) && ps->IsA(APBPlayerState::StaticClass()) && static_cast<APBPlayerState*>(ps)->bIsABot
        ? static_cast<APBPlayerState*>(ps)->GetGenericTeamId().TeamID : 255;
}
inline brt::bot_contact::Difficulty DifficultyOf(APBAIController* ai) {
    using brt::bot_contact::Difficulty;
    const auto name=ai->Class->GetName();
    return name=="BP_PBAIController_Hard_C"?Difficulty::Hard:
        name=="BP_PBAIController_Easy_C"?Difficulty::Easy:Difficulty::Normal;
}
struct Flank {
    Identity cover{}, mover{}, life{};
    FVector coverAt{}, contact{}, start{}, goal{};
    FVector earlierGoal{};
    Time supplied{}, until{}, nextTry{}, retry{};
    bool progress{}, earlierSet{}, earlierReached{};
    unsigned candidates{}, restarts{};
};
inline brt::bot_route::Vec Vec(FVector at) {return {at.X,at.Y,at.Z};}
inline bool CurrentPath(APBAIController* ai, FVector goal) {
    auto* path=ai->GetPathFollowingComponent();
    return Valid(path) && ai->GetMoveStatus()==EPathFollowingStatus::Moving &&
        DistanceSq(path->GetPathDestination(),goal)<300.f*300.f;
}
inline void FinishFlank(Flank& team) {
    team.mover={};team.life={};team.progress=false;
}
inline FName MoveGoal() {static const auto key=brt::bot_birth::Name("MoveTarget");return key;}
inline FName MoveReached() {static const auto key=brt::bot_birth::Name("bHasReachedGoal");return key;}
inline void SetFlankGoal(APBAIController* ai,const Flank& team) {
    ai->Blackboard->SetValueAsVector(MoveGoal(),team.goal);
    ai->Blackboard->SetValueAsBool(MoveReached(),false);
}
inline const std::vector<FVector>& NativeWaypoints(UWorld* world, Time now) {
    static thread_local std::vector<FVector> points;
    static thread_local Identity level{};
    static thread_local Time refresh{};
    const auto id=Id(world->AuthorityGameMode);
    if(id==level && now<refresh)return points;
    level=id;refresh=now+std::chrono::seconds(4);points.clear();
    auto* manager=USubsystemBlueprintLibrary::GetWorldSubsystem(world,UWSWaypointManager::StaticClass());
    if(!Valid(manager))return points;
    const auto& actors=static_cast<UWSWaypointManager*>(manager)->Waypoints;
    if(actors.Num()<1 || actors.Num()>2048)return points;
    for(auto* wp:actors){
        if(!Valid(wp) || wp->IsActorBeingDestroyed())continue;
        const auto point=wp->K2_GetActorLocation();
        if(brt::bot_pod::WorldPoint(point.X,point.Y,point.Z))points.push_back(point);
    }
    return points;
}
inline bool SideRoute(UWorld* world, APBAIController* ai, APBCharacter* pawn, Seat& seat,
                      Flank& team, int teamNum, bool available, Time now, const char* level) {
    const auto from=pawn->K2_GetActorLocation();
    if(team.mover==seat.ai){
        const bool ours=team.life==seat.pawn && CurrentPath(ai,team.goal);
        const bool boardOurs=team.life==seat.pawn && Valid(ai->Blackboard) && ai->Blackboard->IsVectorValueSet(MoveGoal()) &&
            DistanceSq(ai->Blackboard->GetValueAsVector(MoveGoal()),team.goal)<10.f*10.f;
        const auto advance=brt::bot_flank::Progress(Vec(team.start),Vec(team.goal),Vec(from));
        if(team.life==seat.pawn && advance>=400.f && !team.progress){
            ServerLog(std::string("[BRT-BOT-POD] ")+level+" flank progress-cm="+std::to_string(int(advance))+" team="+std::to_string(teamNum));
            team.progress=true;
        }
        if(available && team.life==seat.pawn && now<team.until && DistanceSq(from,team.goal)>450.f*450.f){
            if(ours){
                if(!boardOurs)SetFlankGoal(ai,team);
                return true;
            }
            // 原版移动服务可以接手同一目标；补发次数有限，不能持续抢占原版任务。
            if(boardOurs && ai->GetMoveStatus()==EPathFollowingStatus::Idle && now>=team.retry && team.restarts<2){
                ++team.restarts;team.retry=now+std::chrono::milliseconds(550);
                if(ai->MoveToLocation(team.goal,300,false,true,false,false,{},false)==EPathFollowingRequestResult::RequestSuccessful)
                    return true;
            }
        }
        if(ours && !seat.hook.serial)ai->StopMovement();
        if(boardOurs){
            if(team.earlierSet)ai->Blackboard->SetValueAsVector(MoveGoal(),team.earlierGoal);
            else ai->Blackboard->ClearValue(MoveGoal());
            ai->Blackboard->SetValueAsBool(MoveReached(),team.earlierReached);
        }
        FinishFlank(team);
        return false;
    }
    if(!available || (team.mover.serial && now<team.until) || !team.cover.serial ||
       team.cover==seat.ai || now-team.supplied>std::chrono::milliseconds(900) ||
       now<team.nextTry || seat.hook.serial || !Valid(ai->Blackboard) || DistanceSq(from,team.coverAt)>3200.f*3200.f)return false;
    const auto& points=NativeWaypoints(world,now);
    if(points.empty())return false;
    std::array<std::pair<float,FVector>,2> best{{{-1,{}},{-1,{}}}};
    for(const auto& point:points){
        const auto score=brt::bot_flank::Score(Vec(from),Vec(team.coverAt),Vec(team.contact),Vec(point));
        if(score<=0 || (best[0].first>0 && DistanceSq(best[0].second,point)<350.f*350.f))continue;
        if(score>best[0].first){best[1]=best[0];best[0]={score,point};}
        else if(score>best[1].first)best[1]={score,point};
    }
    // 一名候选无侧路时，可在本轮接着检查少量队友，避免按照座位号饿死后面的席位。
    if(best[0].first<=0){if(++team.candidates>=3)team.nextTry=now+std::chrono::milliseconds(1400);return false;}
    team.nextTry=now+std::chrono::milliseconds(1700);
    for(const auto& [score,goal]:best){
        if(score<=0)continue;
        if(ai->MoveToLocation(goal,300,false,true,false,false,{},false)!=EPathFollowingRequestResult::RequestSuccessful)continue;
        team.mover=seat.ai;team.life=seat.pawn;team.start=from;team.goal=goal;team.progress=false;
        team.until=now+std::chrono::seconds(8);
        team.nextTry=now+std::chrono::seconds(10);
        team.retry=now+std::chrono::milliseconds(550);team.restarts=0;
        team.earlierSet=ai->Blackboard->IsVectorValueSet(MoveGoal());
        team.earlierGoal=team.earlierSet?ai->Blackboard->GetValueAsVector(MoveGoal()):FVector{};
        team.earlierReached=ai->Blackboard->GetValueAsBool(MoveReached());
        SetFlankGoal(ai,team);
        seat.followingMark=false;
        ServerLog(std::string("[BRT-BOT-POD] ")+level+" flank accepted team="+std::to_string(teamNum));
        return true;
    }
    return false;
}
inline void PlanRoles(APBGameMode* mode,Roster& reserved,std::array<int,2>& teamIds) {
    int sizes[2]{};
    for(auto* ai:mode->BotControllers)if(Valid(ai) && ai->HasAuthority()){
        const int team=BotTeam(ai);
        if(team==255)continue;
        for(int side=0;side<2;++side)if(teamIds[side]==team || teamIds[side]<0){teamIds[side]=team;++sizes[side];break;}
    }
    for(int side=0;side<2;++side){
        auto& seats=reserved[side];
        for(auto& assigned:seats)if(assigned.serial){
            bool present=false;
            for(auto* ai:mode->BotControllers)if(Valid(ai) && Id(ai)==assigned && BotTeam(ai)==teamIds[side]){present=true;break;}
            if(!present)assigned={};
        }
        for(auto* ai:mode->BotControllers){
            if(!Valid(ai) || !ai->HasAuthority() || BotTeam(ai)!=teamIds[side] || !ai->bIsRandomRoleBehaviorConfigEachTimes)continue;
            const auto id=Id(ai);
            if(id.serial<1 || std::find(seats.begin(),seats.end(),id)!=seats.end())continue;
            const auto cls=ai->Class->GetName();
            const bool easy=cls=="BP_PBAIController_Easy_C";
            if(!easy && cls!="BP_PBAIController_Normal_C")continue;
            const int n=easy?1:3;
            auto* cdo=Defaults(ai);
            if(!cdo || cdo->RoleBehaviorConfigs.Num()!=n || ai->RoleBehaviorConfigs.Num()!=n ||
               &cdo->RoleBehaviorConfigs[0]==&ai->RoleBehaviorConfigs[0])continue;
            const FPBAIRoleBehaviorPair* base=nullptr;
            for(const auto& row:cdo->RoleBehaviorConfigs)if(row.Character.RowName.ToString()=="AI_PEACE" && Valid(row.BTAsset) &&
                row.BTAsset->GetName()=="BT_PBAIController_Easy_Peace"){base=&row;break;}
            if(!base || !Valid(base->Character.DataTable))continue;
            for(int k=0;k<brt::bot_pod::Specialists(easy,sizes[side]);++k){
                if(seats[k].serial)continue;
                const char* roles[]={"AI_PROBE","AI_FIXER","AI_FORT"};
                auto row=brt::bot_birth::Name(roles[k]);
                auto* role=brt::bot_birth::Find<FPBCharacterDefinitionRow>(base->Character.DataTable,"PBCharacterDefinitionRow",row);
                if(!role || !role->bIsBot)continue;
                for(auto& entry:ai->RoleBehaviorConfigs){entry=*base;entry.Character.RowName=row;}
                seats[k]=id;
                ServerLog("[BRT-BOT-POD] native role reserved team="+std::to_string(teamIds[side])+" row="+roles[k]+" tree="+base->BTAsset->GetName());
                break;
            }
        }
    }
}
inline bool VisualContact(UWorld* world,APBAIController* ai,APBCharacter* pawn,APBCharacter* target,FVector& hint,bool& damaged){
    if(!target || !target->IsAlive() || !pawn->IsEnemyForPawn(target) || !Valid(ai->PerceptionComponent))return false;
    FActorPerceptionBlueprintInfo contact{};
    if(!ai->PerceptionComponent->GetActorsPerception(target,&contact) || contact.Target!=target)return false;
    bool visual=false;
    for(const auto& stimulus:contact.LastSensedStimuli){
        if(!stimulus.bSuccessfullySensed)continue;
        const auto sense=UAIPerceptionSystem::GetSenseClassForStimulus(world,stimulus).Get();
        if(sense==UAISense_Sight::StaticClass())visual=true;
        if(sense==UAISense_Damage::StaticClass() && stimulus.AGE>=0 && stimulus.AGE<=1.5f){
            // 使用事件当时的来向，在当时的收听点附近调查，不读攻击者现在的坐标。
            const auto a=stimulus.ReceiverLocation,b=stimulus.StimulusLocation;
            const float dx=b.X-a.X,dy=b.Y-a.Y,dz=b.Z-a.Z,d=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(brt::bot_pod::WorldPoint(a.X,a.Y,a.Z) && brt::bot_pod::WorldPoint(b.X,b.Y,b.Z) && d>=1){
                const float s=(std::min)(d,600.f)/d;
                hint={a.X+s*dx,a.Y+s*dy,a.Z+s*dz};damaged=true;
            }
        }
    }
    if(!visual || (Valid(target->MarkableComponent) && target->MarkableComponent->bInSmokeObscuringZone))return false;
    return ai->LineOfSightTo(target,{},false);
}
inline void CorrectAim(APBAIController* ai, APBCharacter* pawn, APBCharacter* enemy, Seat& slot,
                       int64_t ms, const char* level) {
    auto* gun=pawn->CurrentWeapon;
    if(!Valid(gun) || !(slot.aimGun==Id(gun)) || !slot.aimCorrection.targetShots || gun->IsInReloadState())return;
    const auto offset=slot.aimCorrection.Sample(ms,gun->GetCurrentAmmoInClip(),pawn->GetDistanceTo(enemy));
    if(slot.aimLogged && !slot.aimRoundsLogged && slot.aimCorrection.shots>=2){
        ServerLog(std::string("[BRT-BOT-POD] ")+level+" aim correction observed-rounds="+std::to_string(slot.aimCorrection.shots));
        slot.aimRoundsLogged=true;
    }
    if(offset.yaw==0.f)return;
    static const auto key=brt::bot_birth::Name("AimLocation");
    const auto target=ai->Blackboard->IsVectorValueSet(key)?ai->Blackboard->GetValueAsVector(key):enemy->K2_GetActorLocation();
    FVector eyes{};FRotator ignored{};pawn->GetActorEyesViewPoint(&eyes,&ignored);
    if(!brt::bot_pod::WorldPoint(target.X,target.Y,target.Z) || DistanceSq(eyes,target)<100.f*100.f)return;
    auto aim=UKismetMathLibrary::FindLookAtRotation(eyes,target);
    const auto current=ai->GetControlRotation();
    const auto within=[](float a,float b){return std::abs(std::remainder(a-b,360.f))<9.f;};
    if(!within(current.Yaw,aim.Yaw) || !within(current.Pitch,aim.Pitch))return;
    aim.Yaw+=offset.yaw;aim.Pitch+=offset.pitch;aim.Roll=current.Roll;
    ai->SetControlRotation(aim);
    if(!slot.aimLogged){
        ServerLog(std::string("[BRT-BOT-POD] ")+level+" aim correction rounds="+std::to_string(slot.aimCorrection.targetShots));
        slot.aimLogged=true;
    }
}
inline bool StaticAnchor(APBCharacter* pawn,APBCatchingModule* hook,FVector goal,FPBCaughtData& anchor) {
    FVector start{};FRotator ignored{};pawn->GetActorEyesViewPoint(&start,&ignored);
    const float x=goal.X-start.X,y=goal.Y-start.Y,z=goal.Z-start.Z;
    const float length=std::sqrt(x*x+y*y+z*z),range=hook->DataConfig.HookLaunchMaxDistance;
    if(!(length>=1800 && range>=900 && std::isfinite(range)))return false;
    const auto rays=brt::bot_route::Rays({x,y,z});
    const float reach=(std::min)(length,range);float best=-1;
    static const auto profile=brt::bot_birth::Name("BlockAll");TArray<AActor*> omit{};
    for(auto d:rays){
        FHitResult hit{};
        if(!UKismetSystemLibrary::LineTraceSingleByProfile(pawn,start,{start.X+d.x*reach,start.Y+d.y*reach,start.Z+d.z*reach},
           profile,false,omit,EDrawDebugTrace::None,&hit,true,{},{},0) || !hit.bBlockingHit || hit.bStartPenetrating)continue;
        auto* component=hit.Component.Get();auto* actor=hit.Actor.Get();
        if(!Valid(component)||!Valid(actor)||actor==pawn||actor->IsActorBeingDestroyed()||
           component->GetOwner()!=actor||component->Mobility!=EComponentMobility::Static||
           component->GetCollisionObjectType()!=ECollisionChannel::ECC_WorldStatic)continue;
        brt::bot_route::Vec delta{hit.ImpactPoint.X-start.X,hit.ImpactPoint.Y-start.Y,hit.ImpactPoint.Z-start.Z};
        const float forward=brt::bot_route::Dot(rays[0],delta);
        const auto side=brt::bot_route::Plus(delta,brt::bot_route::Scale(rays[0],-forward));
        const float score=brt::bot_route::Score(forward,brt::bot_route::Dot(side,side),length,range,hook->DataConfig.SnappingStopperDistance);
        if(score<=best)continue;
        best=score;anchor.CaughtObject=actor;anchor.CaughtComponent=component;anchor.CaughtLocation=hit.ImpactPoint;
        anchor.SurfaceNormal=hit.ImpactNormal;anchor.CaughtObjectType=ECatchedObjectType::Static;
    }
    return best>=0;
}
inline void Maneuver(APBAIController* ai,APBCharacter* pawn,Seat& slot,bool busy,Time now) {
    static const FName move=brt::bot_birth::Name("MoveTarget"), reached=brt::bot_birth::Name("bHasReachedGoal");
    if(slot.sampleMotion!=Time{} && now>=slot.sampleMotion){
        const auto v=pawn->GetVelocity();
        ServerLog("[BRT-BOT-POD] maneuver sample speed-before="+std::to_string(std::sqrt(slot.beforeMotion))+
            " speed-after="+std::to_string(std::sqrt(v.X*v.X+v.Y*v.Y+v.Z*v.Z)));
        slot.sampleMotion={};
    }
    const bool native=Valid(ai->Blackboard) && ai->Blackboard->IsVectorValueSet(move);
    const auto boardGoal=native ? ai->Blackboard->GetValueAsVector(move) : FVector{};
    const bool validGoal=native && brt::bot_pod::WorldPoint(boardGoal.X,boardGoal.Y,boardGoal.Z);
    const bool reachedGoal=native && ai->Blackboard->GetValueAsBool(reached);
    // 已到达的旧目标不能遮住新发起的原生导航，例如受伤后去医疗站。
    const auto status=ai->GetMoveStatus();
    const auto segment=status==EPathFollowingStatus::Moving ? ai->GetImmediateMoveDestination():FVector{};
    const auto here=pawn->K2_GetActorLocation();
    const float sx=segment.X-here.X,sy=segment.Y-here.Y,sz=segment.Z-here.Z;
    const bool hasSegment=status==EPathFollowingStatus::Moving && brt::bot_pod::WorldPoint(segment.X,segment.Y,segment.Z) &&
        sx*sx+sy*sy+sz*sz>1;
    const auto source=hasSegment?brt::bot_pod::RouteSource::Navigation:brt::bot_pod::ChooseRoute(validGoal,reachedGoal,false);
    const bool route=source!=brt::bot_pod::RouteSource::None;
    const auto pos=here, goal=source==brt::bot_pod::RouteSource::Blackboard?boardGoal:(route?segment:pos);
    // 仅恢复原生巡逻树已经选出的路点；不窥看敌人，也不替换正在运行的目标任务。
    if(!route && !busy && !slot.held.serial && !slot.preparing.serial && !slot.hook.serial &&
       status==EPathFollowingStatus::Idle && Valid(ai->Blackboard) && now>=slot.nextPatrol){
        if(slot.idleSince==Time{})slot.idleSince=now;
        static const FName wp=brt::bot_birth::Name("CurrentWaypoint");
        auto* obj=ai->Blackboard->GetValueAsObject(wp);
        if(Valid(obj) && obj->IsA(AWSWaypoint::StaticClass())){
            auto* dest=static_cast<AWSWaypoint*>(obj);auto id=Id(dest);
            if(!(id==slot.patrolWaypoint)){slot.patrolWaypoint=id;slot.patrolSince=now;}
            if(now-slot.patrolSince>=std::chrono::seconds(2) && UGameplayStatics::GetGameState(dest)==UGameplayStatics::GetGameState(pawn) &&
               !dest->IsActorBeingDestroyed() && pawn->GetDistanceTo(dest)>600 && ai->LineOfSightTo(dest,{},false)){
                // 要求完整寻路，不以穿过障碍的直飞代替。
                auto r=ai->MoveToActor(dest,250,false,true,true,{},false);
                if(r==EPathFollowingRequestResult::RequestSuccessful)ServerLog("[BRT-BOT-POD] native patrol resumed");
                slot.nextPatrol=now+std::chrono::seconds(8);
            } else slot.nextPatrol=now+std::chrono::seconds(1);
        }else {
            slot.patrolWaypoint={};slot.nextPatrol=now+std::chrono::seconds(2);
            if(now-slot.idleSince>=std::chrono::seconds(4)){
                // 无战斗、无寻路、无原生巡逻点时归向最近的可见友方真人；不查询敌人位置。
                auto* state=UGameplayStatics::GetGameState(pawn);APBCharacter* buddy=nullptr;float nearest=4500;
                if(Valid(state) && state->PlayerArray.Num()<=64)
                    for(auto* ps:state->PlayerArray){
                        if(!Valid(ps)||!ps->IsA(APBPlayerState::StaticClass()))continue;
                        auto* ally=static_cast<APBPlayerState*>(ps);
                        if(ally->bIsABot || !Friendly(pawn->PBPlayerState,ally))continue;
                        auto* actor=ally->PawnPrivate;
                        if(!Valid(actor)||!actor->IsA(APBCharacter::StaticClass()))continue;
                        auto* mate=static_cast<APBCharacter*>(actor);const float d=pawn->GetDistanceTo(mate);
                        if(mate->IsAlive() && d>1200 && d<nearest && ai->LineOfSightTo(mate,{},false)){buddy=mate;nearest=d;}
                    }
                if(buddy){
                    const auto r=ai->MoveToActor(buddy,800,false,true,true,{},false);
                    if(r==EPathFollowingRequestResult::RequestSuccessful)ServerLog("[BRT-BOT-POD] friendly regroup accepted");
                    slot.nextPatrol=now+std::chrono::seconds(8);
                }
            }
        }
    } else if(route || busy || status!=EPathFollowingStatus::Idle){slot.patrolWaypoint={};slot.idleSince={};}
    const auto v=pawn->GetVelocity(), f=pawn->GetActorForwardVector();
    const float x=goal.X-pos.X,y=goal.Y-pos.Y,z=goal.Z-pos.Z;
    const float distSq=x*x+y*y+z*z,speedSq=v.X*v.X+v.Y*v.Y+v.Z*v.Z,dot=x*f.X+y*f.Y+z*f.Z;
    const bool blocked=busy || slot.held.serial || slot.preparing.serial || !route || !brt::bot_pod::WorldPoint(goal.X,goal.Y,goal.Z);
    const bool forward=slot.startedRun ? dot>0 && dot*dot>0.16f*distSq :
        brt::bot_pod::AlignedForModule(distSq,dot);
    auto run=brt::bot_pod::FastMove(slot.startedRun,blocked,forward,distSq);
    if(slot.startedRun && pawn->IsRunning() && !slot.confirmedRun){
        slot.confirmedRun=true;
        ServerLog("[BRT-BOT-POD] fast move active");
    }
    const bool runRejected=slot.startedRun && !pawn->IsRunning() &&
        now-slot.runSince>=std::chrono::milliseconds(1300);
    if(run==brt::bot_pod::RunInput::Release || runRejected){
        pawn->ReleaseFastMove();slot.startedRun=false;
        slot.nextRun=now+std::chrono::seconds(runRejected?3:1);
        const float dx=pos.X-slot.runOrigin.X,dy=pos.Y-slot.runOrigin.Y,dz=pos.Z-slot.runOrigin.Z;
        ServerLog("[BRT-BOT-POD] fast move released held-ms="+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now-slot.runSince).count())+
            " travel-cm="+std::to_string(int(std::sqrt(dx*dx+dy*dy+dz*dz))));
    } else if(run==brt::bot_pod::RunInput::Press && !pawn->IsRunning() && now>=slot.nextRun){
        pawn->PressFastMove();slot.startedRun=true;slot.confirmedRun=false;slot.runSince=now;slot.runOrigin=pos;
        slot.beforeMotion=speedSq;slot.sampleMotion=now+std::chrono::milliseconds(600);
    }
    auto* m=pawn->GetCurrentMobilityModule();
    if(Valid(m) && m->OwnerCharacter==pawn && now>=slot.nextModuleLog){
        const auto id=Id(m);
        if(!(id==slot.reportedModule)){
            slot.reportedModule=id;
            ServerLog(std::string("[BRT-BOT-POD] mobility equipped=")+(m->IsA(APBCatchingModule::StaticClass())?"grapple":
                 m->IsA(APBOverBoostModule::StaticClass())?"boost":m->IsA(APBDashModule::StaticClass())?"dash":"other"));
        }
        slot.nextModuleLog=now+std::chrono::seconds(2);
    }
    if(slot.hook.serial){
        if(!Valid(m)||!m->IsA(APBCatchingModule::StaticClass())||m->OwnerCharacter!=pawn||Id(m)!=slot.hook){slot.hook={};return;}
        auto* h=static_cast<APBCatchingModule*>(m);
        if(h->CurrentHookStatus==EPBHookStatus::Locked && !slot.hookLocked){
            slot.hookLocked=true;slot.hookTracked=now;slot.hookOrigin=pos;slot.snapObserved=false;ServerLog("[BRT-BOT-POD] grapple locked");
        }
        if(slot.hookLocked && pawn->IsSnapping())slot.snapObserved=true;
        if(brt::bot_pod::ReleaseGrapple(busy || slot.held.serial || slot.preparing.serial,
                                      now>=slot.hookUntil, DistanceSq(pos,slot.hookGoal))){
            if(h->CurrentHookStatus==EPBHookStatus::Locked)h->ServerUnlockHook();
            else if(h->CurrentHookStatus==EPBHookStatus::Launching)h->ServerRecycleHook();
            slot.hook={};
        } else if(h->CurrentHookStatus==EPBHookStatus::Ready || h->CurrentHookStatus==EPBHookStatus::Recycling)slot.hook={};
        if(slot.hookLocked && !slot.hook.serial){
            const auto dx=pos.X-slot.hookOrigin.X,dy=pos.Y-slot.hookOrigin.Y,dz=pos.Z-slot.hookOrigin.Z;
            ServerLog("[BRT-BOT-POD] grapple interval locked-ms="+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now-slot.hookTracked).count())+
                      " travel-cm="+std::to_string(int(std::sqrt(dx*dx+dy*dy+dz*dz))));
            const auto distance=[&](FVector p){const float x=p.X-slot.hookGoal.X,y=p.Y-slot.hookGoal.Y,z=p.Z-slot.hookGoal.Z;return std::sqrt(x*x+y*y+z*z);};
            ServerLog("[BRT-BOT-POD] grapple outcome snapped="+std::to_string(slot.snapObserved?1:0)+
                      " goal-progress-cm="+std::to_string(int(distance(slot.hookOrigin)-distance(pos))));
        }
        return;
    }
    if(blocked || !brt::bot_pod::AlignedForModule(distSq,dot) || now<slot.nextMotion)return;
    const bool canModule=Valid(m)&&m->OwnerCharacter==pawn&&m->bIsEnabled&&m->HasAuthority()&&!m->IsActivated();
    bool active=false;
    if(canModule && m->IsA(APBOverBoostModule::StaticClass()) && !static_cast<APBOverBoostModule*>(m)->bInCoolDown){
        auto* boost=static_cast<APBOverBoostModule*>(m);boost->ServerActivateOverBoost();active=boost->bIsActivated;
        ServerLog(std::string("[BRT-BOT-POD] overboost requested active=")+(active?"1":"0"));
    } else if(canModule && m->IsA(APBDashModule::StaticClass()) && pawn->CanDash() && pawn->DashHasCooledDown()){
        static_cast<APBDashModule*>(m)->ServerStartDash();active=m->IsActivated() || !pawn->DashHasCooledDown();
        ServerLog(std::string("[BRT-BOT-POD] dash requested state-changed=")+(active?"1":"0"));
    } else if(canModule && m->IsA(APBCatchingModule::StaticClass())){
        auto* h=static_cast<APBCatchingModule*>(m);FPBCaughtData anchor{};
        auto destination=goal;
        auto* path=ai->GetPathFollowingComponent();
        if(distSq<1800.f*1800.f && hasSegment && Valid(path)){
            const auto end=path->GetPathDestination();
            const float dx=end.X-pos.X,dy=end.Y-pos.Y,dz=end.Z-pos.Z;
            const float distance=dx*dx+dy*dy+dz*dz, along=dx*x+dy*y+dz*z;
            if(brt::bot_pod::WorldPoint(end.X,end.Y,end.Z) && distance>=1800.f*1800.f &&
               along>0 && along*along>0.75f*distance*distSq)
                destination=end;
        }
        if(!h->bIsInCoolDown && h->CurrentHookStatus==EPBHookStatus::Ready && !pawn->IsInHookUsingState() &&
           pawn->GetHasCatchingCooledDown() && StaticAnchor(pawn,h,destination,anchor)){
            h->ServerPrepareToLaunchHook();h->ServerLaunchHook(anchor);
            slot.hook=Id(h);slot.hookUntil=now+std::chrono::seconds(5);slot.hookLocked=false;slot.hookGoal=destination;active=true;
            ServerLog("[BRT-BOT-POD] grapple requested static-anchor");
        }
    }
    if(active){
        slot.beforeMotion=speedSq;slot.sampleMotion=now+std::chrono::milliseconds(600);
    }
    slot.nextMotion=now+std::chrono::seconds(active?6+slot.ai.serial%4:2);
}
template<class Covered>
inline APBCharacter* UntreatedPatient(UWorld* world,APBCharacter* pawn,bool teammates,Covered covered) {
    brt::bot_medical::PatientChoice<APBCharacter*> choice;
    choice.Consider(pawn,0,pawn->GetAirTightnessPercentage(),pawn->bIsFixingAirtightnessByMedStation,covered);
    if(choice.patient || !teammates || !Valid(world->GameState) || world->GameState->PlayerArray.Num()>64)return choice.patient;
    for(auto* ps:world->GameState->PlayerArray){
        if(!Valid(ps) || !ps->IsA(APBPlayerState::StaticClass()) || !Friendly(pawn->PBPlayerState,static_cast<APBPlayerState*>(ps)))continue;
        auto* other=ps->PawnPrivate;
        if(other==pawn || !Valid(other) || !other->IsA(APBCharacter::StaticClass()))continue;
        auto* mate=static_cast<APBCharacter*>(other);
        if(mate->IsAlive())choice.Consider(mate,pawn->GetDistanceTo(mate),mate->GetAirTightnessPercentage(),
            mate->bIsFixingAirtightnessByMedStation,covered);
    }
    return choice.patient;
}
inline bool TryRouteHatch(APBCharacter* pawn, const FHitResult& hit, Seat& slot, Time now) {
    if(now<slot.nextHatch || !hit.bBlockingHit)return false;
    auto* actor=hit.Actor.Get();
    if(!Valid(actor) || !actor->IsA(APBAirLockHatch::StaticClass()))return false;
    auto* door=static_cast<APBAirLockHatch*>(actor);
    if(door->bIsOpen || !Valid(door->AirLockCenter) ||
       door->GetEventType()!=EPBInteractionEventType::OpenAirLockHatch || !door->IsValidInteractor(pawn))return false;
    // 走原版的交互与气闸联锁；下一帧继续使用原航路，不对已开的门发送关闭操作。
    slot.nextHatch=now+std::chrono::seconds(2);
    pawn->ServerInteractWithScene(door,EPBInteractionEventType::OpenAirLockHatch,pawn->K2_GetActorLocation());
    if(door->bIsOpen)ServerLog("[BRT-BOTS] opened route hatch "+door->GetName());
    return door->bIsOpen;
}

inline FHitResult TraceRoute(APBCharacter* pawn, FVector from, FVector end) {
    static const auto profile=brt::bot_birth::Name("BlockAll");
    FHitResult hit{};TArray<AActor*> ignore{};
    UKismetSystemLibrary::SphereTraceSingleByProfile(pawn,from,end,25,profile,false,ignore,EDrawDebugTrace::None,&hit,true,{},{},0);
    return hit;
}

inline void MovingRouteHatch(APBAIController* ai, APBCharacter* pawn, Seat& slot, Time now) {
    if(now<slot.nextHatch || pawn->IsSnapping() || ai->GetMoveStatus()!=EPathFollowingStatus::Moving ||
       DistanceSq(pawn->GetVelocity(),{})>=175.f*175.f)return;
    const auto from=pawn->K2_GetActorLocation();
    const auto step=ai->GetImmediateMoveDestination();
    if(brt::bot_pod::WorldPoint(step.X,step.Y,step.Z) && DistanceSq(from,step)>25.f*25.f){
        const auto dir=brt::bot_route::Unit({step.X-from.X,step.Y-from.Y,step.Z-from.Z});
        TryRouteHatch(pawn,TraceRoute(pawn,from,{from.X+dir.x*300,from.Y+dir.y*300,from.Z+dir.z*300}),slot,now);
    }
    slot.nextHatch=(std::max)(slot.nextHatch,now+std::chrono::milliseconds(650));
}

inline void PracticeSteer(APBAIController* ai, APBCharacter* pawn, const TArray<APBCapturableZoneV2*>& zones,
                         Seat& slot, bool free, bool hasNavigation, bool usesHatches, Time now) {
    if(!free || !Valid(ai->Blackboard) ||
        !Valid(pawn->PBPlayerState) || pawn->GetGameTimeSinceCreation()<1.f){slot.steeringUntil={};return;}
    const auto status=ai->GetMoveStatus();
    if(status!=EPathFollowingStatus::Idle)slot.steeringUntil={};
    if(now<slot.steeringAt)return;
    slot.steeringAt=now+std::chrono::milliseconds(650);
    slot.steeringUntil={};
    const auto from=pawn->K2_GetActorLocation();
    if(status!=EPathFollowingStatus::Idle)return;
    const auto camp=pawn->PBPlayerState->GetCampID();
    APBCapturableZoneV2* target=nullptr;
    float best=1.e9f;
    for(auto* zone:zones){
        if(!Valid(zone) || !zone->bIsActived || zone->GetOccupationCampID()==camp)continue;
        if(zone->IsPlayerIn(pawn->PBPlayerState))return;
        const float distance=DistanceSq(from,zone->K2_GetActorLocation());
        if(distance<best){target=zone;best=distance;}
    }
    if(!target)return;
    const auto goal=target->K2_GetActorLocation();
    if(best<=150.f*150.f || !brt::bot_pod::WorldPoint(goal.X,goal.Y,goal.Z))return;
    if(hasNavigation &&
        ai->MoveToLocation(goal,180,false,true,false,false,{},false)==EPathFollowingRequestResult::RequestSuccessful){
        ai->Blackboard->SetValueAsVector(MoveGoal(),goal);
        ai->Blackboard->SetValueAsBool(MoveReached(),false);
        return;
    }
    // 无飞行导航的图仍可用实际角色移动靠近据点。只选无遮挡的短段，碰撞由原版处理。
    const auto del=brt::bot_route::Vec{goal.X-from.X,goal.Y-from.Y,goal.Z-from.Z};
    const float step=(std::min)(450.f,std::sqrt(best));
    const auto forward=brt::bot_route::Unit(del);
    const auto side=brt::bot_route::Unit(brt::bot_route::Cross(forward,std::abs(forward.z)<.85f?brt::bot_route::Vec{0,0,1}:brt::bot_route::Vec{0,1,0}));
    const auto up=brt::bot_route::Cross(side,forward);
    const brt::bot_route::Vec alternatives[]={forward,brt::bot_route::Plus(forward,side),brt::bot_route::Plus(forward,brt::bot_route::Scale(side,-1)),
        brt::bot_route::Plus(forward,up),brt::bot_route::Plus(forward,brt::bot_route::Scale(up,-1)),side,brt::bot_route::Scale(side,-1),up,brt::bot_route::Scale(up,-1)};
    for(size_t i=0;i<std::size(alternatives);++i){
        const auto dir=brt::bot_route::Unit(alternatives[i]);
        const FVector end{from.X+dir.x*step,from.Y+dir.y*step,from.Z+dir.z*step};
        const auto hit=TraceRoute(pawn,from,end);
        if(usesHatches && i==0 && TryRouteHatch(pawn,hit,slot,now))return;
        if(hit.bBlockingHit || hit.bStartPenetrating)continue;
        slot.steering={dir.x,dir.y,dir.z};slot.steeringUntil=now+std::chrono::milliseconds(850);
        if(!slot.practiceMoved){slot.practiceMoved=true;ServerLog("[BRT-BOTS] practice objective fallback team="+std::to_string(BotTeam(ai)));}
        return;
    }
}

inline void Tick(UWorld* world) {
    static thread_local Time scan{};
    static thread_local Identity room{};
    static thread_local std::array<Seat,32> seats{};
    static thread_local Roster reserved{};
    static thread_local std::array<int,2> teamIds{-1,-1};
    static thread_local Time nextRoster{};
    static thread_local std::array<Time,2> nextTeamRecon{};
    static thread_local std::array<Flank,2> flanks{};
    static thread_local bool practice=false;
    static thread_local bool hasNavigation=false;
    static thread_local bool usesHatches=false;
    const auto now = Clock::now();
    if(practice && world && world->AuthorityGameMode && room==Id(world->AuthorityGameMode)){
        auto* mode=static_cast<APBGameMode*>(world->AuthorityGameMode);
        if(mode->IsRoundInProgress())for(const auto& seat:seats){
            if(now>=seat.steeringUntil)continue;
            auto* ai=static_cast<APBAIController*>(FWeakObjectPtr{seat.ai.index,seat.ai.serial}.Get());
            auto* pawn=static_cast<APBCharacter*>(FWeakObjectPtr{seat.pawn.index,seat.pawn.serial}.Get());
            if(ai && pawn && ai->Pawn==pawn && pawn->IsAlive() && !pawn->IsSnapping() &&
               !pawn->IsFiring() && ai->GetMoveStatus()==EPathFollowingStatus::Idle)
                pawn->AddMovementInput(seat.steering,1.f,false);
        }
    }
    if (now < scan || !world || !Valid(world->AuthorityGameMode) ||
        !world->AuthorityGameMode->IsA(APBGameMode::StaticClass())) return;
    scan = now + std::chrono::milliseconds(200);
    brt::bot_probe::Tick(world);
    auto* mode = static_cast<APBGameMode*>(world->AuthorityGameMode);
    if (mode->BotControllers.Num() <= 0 || mode->BotControllers.Num() > int(seats.size())) return;
    const auto roomId = Id(mode);
    if (roomId.serial <= 0) return;
    if (!(room == roomId)) {
        seats={}; reserved={}; teamIds={-1,-1}; nextRoster={}; nextTeamRecon={}; flanks={}; room=roomId;
        const auto name=mode->Class->GetName();
        practice=brt::bots::IsPracticeRoom(mode) && (name=="PBGameMode_Capture_BP_C" ||
            name=="PBGameMode_Capture_PVE_BP_C" || name=="BP_PBGameMode_Hardcore_C" || name=="PBGameMode_Conquest_BP_C");
        usesHatches=brt::airlock::LocalBotServer(world);
        TArray<AActor*> navigation;
        if(practice) UGameplayStatics::GetAllActorsOfClass(mode,AFlyingNavigationData::StaticClass(),&navigation);
        hasNavigation=navigation.Num()>0;
    }
    TArray<APBCapturableZoneV2*> zones;
    if(practice && mode->IsRoundInProgress()){
        auto* manager=static_cast<UPBWorldManagerV2*>(USubsystemBlueprintLibrary::GetWorldSubsystem(mode,UPBWorldManagerV2::StaticClass()));
        if(Valid(manager))zones=manager->GetCapturableZoneArray();
    }
    const bool planRoster=now>=nextRoster;
    if(planRoster){
        nextRoster=now+std::chrono::seconds(1);
        PlanRoles(mode,reserved,teamIds);
    }
    static const FName targetKey = UKismetStringLibrary::Conv_StringToName(L"TargetActor");
    static const FName aimKey = UKismetStringLibrary::Conv_StringToName(L"bIsNearlyAimed");
    TArray<AActor*> stations;
    bool queried=false;
    for(auto& side:flanks)side.candidates=0;
    for (int i = 0; i < mode->BotControllers.Num(); ++i) {
        auto* ai = mode->BotControllers[i];
        if (!Valid(ai) || !ai->HasAuthority()) continue;
        auto* base = ai->K2_GetPawn();
        if (!Valid(base) || !base->IsA(APBCharacter::StaticClass()) || base->GetController() != ai) continue;
        auto* pawn = static_cast<APBCharacter*>(base);
        auto* vehicle = pawn->CurrentVehicle;
        if (!pawn->IsAlive() || !Valid(pawn->PBPlayerState) || !pawn->PBPlayerState->bIsABot ||
            !Valid(vehicle) || vehicle->OwningCharacter != pawn) continue;
        const auto aiId = Id(ai), pawnId = Id(pawn);
        if (aiId.serial <= 0 || pawnId.serial <= 0) continue;
        // 控制器数组可重排，按弱对象序号保留每名 AI 的松开时刻与冷却。
        Seat* slot = nullptr;
        for (auto& candidate : seats) if (candidate.ai == aiId) { slot = &candidate; break; }
        if (!slot) for (auto& candidate : seats) if (!candidate.ai.serial || now - candidate.seen > std::chrono::seconds(30)) { slot=&candidate; break; }
        if (!slot) continue;
        if (!(slot->ai == aiId && slot->pawn == pawnId)){
            *slot = {aiId,pawnId,{},now+std::chrono::seconds(3)};
        }
        slot->seen = now;
        // 松开时弹量不变不能证明未发射。只采样同一条命、同一肩槽的原挂载。
        for(int side=0;side<2;++side){
            auto& sample=slot->watches[side];
            if(!sample.launcher.serial)continue;
            auto* l=side==0?vehicle->LeftLauncher:vehicle->RightLauncher;
            if(!Valid(l) || Id(l)!=sample.launcher || l->GetOwnerPawn()!=pawn){sample={};continue;}
            const int ammo=l->Magazine.AmmoInClip;
            sample.minimum=(std::min)(sample.minimum,ammo);
            ++sample.samples;
            const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(now-sample.released).count();
            if(age>=2000){
                ServerLog("[BRT-BOT-POD] post-release id="+l->SavedData.ID.ToString()+" side="+std::to_string(side)+
                    " clip-before="+std::to_string(sample.before)+" clip-min-observed="+std::to_string(sample.minimum)+
                    " clip-last="+std::to_string(ammo)+" samples="+std::to_string(sample.samples)+" elapsed-ms="+std::to_string(age));
                sample={};
            }
        }
        const auto age=pawn->GetGameTimeSinceCreation();
        if(!slot->outfitted && age>=0.3f && age<=10.0f && pawn->CurrentWeapon && pawn->PBPlayerState && pawn->CharacterID!=FName{} &&
           (vehicle->LeftLauncher || vehicle->RightLauncher)) {
            slot->outfitted=true;
            brt::bot_birth::Apply(ai,pawn);
        }
        const bool hasBoard=Valid(ai->Blackboard);
        const auto difficulty=DifficultyOf(ai);
        const char* level=brt::bot_contact::Label(difficulty);
        const int team=BotTeam(ai);
        const int teamSlot=team==teamIds[0]?0:team==teamIds[1]?1:-1;
        auto* target = hasBoard ? ai->Blackboard->GetValueAsObject(targetKey) : nullptr;
        const auto recall=std::chrono::milliseconds(brt::bot_contact::MemoryMs);
        const bool resample=hasBoard && !target && slot->lastVisualActor && now-slot->lastVisualTime<=recall;
        if(resample)target=UKismetSystemLibrary::Conv_SoftObjectReferenceToObject(slot->visualCandidate);
        auto* enemy=Valid(target) && target->IsA(APBCharacter::StaticClass()) ? static_cast<APBCharacter*>(target) : nullptr;
        FVector hint{};bool damageAlert=false;
        const auto sensed=VisualContact(world,ai,pawn,enemy,hint,damageAlert);
        const auto ref=enemy?Id(enemy):Identity{};
        const uint64_t key=(uint64_t(uint32_t(ref.serial))<<32)|uint32_t(ref.index);
        const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        // 清除过的黑板键可能尚未被下一次原生侦测填回。空采样不授权追击；
        // Observe 中的最大采样间隔仍会让过期视认重新计时。
        const bool same=slot->contact.actor==key;
        const auto decision=key ? slot->contact.Observe(key,ms,sensed,uint32_t(slot->ai.serial),difficulty):
            brt::bot_contact::Decision::Investigate;
        const bool visible=decision==brt::bot_contact::Decision::Engage;
        if(visible && (!slot->engaging || !same)){
            const auto elapsed=ms-slot->contact.first;
            ServerLog(std::string("[BRT-BOT-POD] ")+level+" contact ready-ms="+std::to_string(elapsed));
            slot->shotLogged=slot->aimLogged=slot->aimRoundsLogged=false;
            auto* gun=pawn->CurrentWeapon;
            slot->aimGun=Valid(gun)?Id(gun):Identity{};
            slot->aimCorrection.Begin(uint32_t(slot->ai.serial),slot->aimSequence++,ms,
                elapsed>0 && Valid(gun)?gun->GetCurrentAmmoInClip():-1);
        }
        slot->engaging=visible;
        if(sensed){
            slot->visualCandidate=UKismetSystemLibrary::Conv_ObjectToSoftObjectReference(enemy);
            slot->lastVisualActor=key;slot->lastVisualPoint=enemy->K2_GetActorLocation();slot->lastVisualTime=now;
            if(resample && visible && !ai->Blackboard->GetValueAsObject(targetKey))ai->Blackboard->SetValueAsObject(targetKey,enemy);
        }
        if(hasBoard && !visible && (enemy || pawn->IsFiring() || pawn->bWantsToFire)){
            static const FName aimPoint=brt::bot_birth::Name("AimLocation"),lastPoint=brt::bot_birth::Name("TargetLocation");
            // 伤害记忆和隔障检测只可报警，不能给原版射击任务提供攻击者的实时对象。
            if(enemy && ai->Blackboard->GetValueAsObject(targetKey)==enemy){
                ai->Blackboard->ClearValue(targetKey);
                if(slot->lastVisualActor==key && now-slot->lastVisualTime<=std::chrono::seconds(2))
                    ai->Blackboard->SetValueAsVector(lastPoint,slot->lastVisualPoint);
                else if(damageAlert)ai->Blackboard->SetValueAsVector(lastPoint,hint);
                else ai->Blackboard->ClearValue(lastPoint);
            }
            ai->Blackboard->ClearValue(aimPoint);ai->Blackboard->SetValueAsBool(aimKey,false);
            if(ai->GetFocusActor()==enemy && enemy)ai->K2_ClearFocus();
            if(pawn->IsFiring() || pawn->bWantsToFire)pawn->StopWeaponFire();
        }
        const bool aimed=visible && ai->Blackboard->GetValueAsBool(aimKey);
        const bool gunBusy=pawn->IsFiring() || pawn->bWantsToFire;
        if(visible && (aimed || gunBusy))CorrectAim(ai,pawn,enemy,*slot,ms,level);
        if(visible && gunBusy && !slot->shotLogged){
            ServerLog(std::string("[BRT-BOT-POD] ")+level+" fire observed-ms="+std::to_string(ms-slot->contact.first));
            slot->shotLogged=true;
        }
        if(gunBusy)slot->gunQuietAt=now+std::chrono::milliseconds(1200);
        const bool quiet=!gunBusy && now>=slot->gunQuietAt;
        if(sensed || slot->noContactSince==Time{})slot->noContactSince=now;
        const int unseen=static_cast<int>((std::min<int64_t>)(2500,
            std::chrono::duration_cast<std::chrono::milliseconds>(now-slot->noContactSince).count()));
        const auto mark=!sensed && (unseen>=2500 || slot->followingMark) ? ReconPoint(world,pawn) : std::optional<FVector>{};
        const bool wounded=brt::bot_pod::Damaged(pawn->GetAirTightnessPercentage());
        const bool available=quiet && !sensed && !wounded && !slot->held.serial && !slot->preparing.serial;
        bool flanking=false;
        if(teamSlot>=0){
            auto& flank=flanks[teamSlot];
            if(visible && (aimed || gunBusy)){
                flank.cover=aiId;flank.coverAt=pawn->K2_GetActorLocation();flank.contact=slot->lastVisualPoint;flank.supplied=now;
            }
            flanking=SideRoute(world,ai,pawn,*slot,flank,team,available && !damageAlert,now,level);
        }
        if(!flanking)ApproachMark(ai,pawn,*slot,mark,available,now);
        Maneuver(ai,pawn,*slot,aimed || gunBusy,now);
        if(usesHatches && available && !slot->hook.serial && mode->IsRoundInProgress())
            MovingRouteHatch(ai,pawn,*slot,now);
        if(practice)PracticeSteer(ai,pawn,zones,*slot,available && !flanking && !mark && !damageAlert && !slot->hook.serial,hasNavigation,usesHatches,now);
        if (slot->held.serial) {
            if (now < slot->release) continue;
            for (auto* l : { vehicle->LeftLauncher, vehicle->RightLauncher })
                if (Valid(l) && Id(l) == slot->held) {
                    l->OnReleased();
                    const auto kind=brt::bot_pod::Classify(l->Class->GetName());
                    if(kind==brt::bot_pod::Kind::Defence || kind==brt::bot_pod::Kind::Medical ||
                       kind==brt::bot_pod::Kind::Hive || kind==brt::bot_pod::Kind::Recon)
                        slot->watches[l==vehicle->LeftLauncher?0:1]={slot->held,now,slot->ammo,l->Magazine.AmmoInClip,1};
                    ServerLog("[BRT-BOT-POD] released id=" + l->SavedData.ID.ToString() +
                        " clip-before=" + std::to_string(slot->ammo) + " clip-after=" + std::to_string(l->Magazine.AmmoInClip));
                    break;
                }
            slot->held = {};
            continue;
        }
        if(slot->preparing.serial){
            bool present=false;
            for(auto* l:{vehicle->LeftLauncher,vehicle->RightLauncher})if(Valid(l)&&Id(l)==slot->preparing){
                present=true;
                const bool hive=l->IsA(APBAutoMissileLauncher::StaticClass());
                const bool recon=brt::bot_pod::Classify(l->Class->GetName())==brt::bot_pod::Kind::Recon;
                if(now>=slot->hiveDeadline || !quiet || (hive && !visible) || (recon && (sensed || mark || wounded)) || l->Magazine.AmmoInClip<=0){
                    if(!l->bIsFiring && !l->bPendingFiring && !l->IsUndeploying()){
                        if(l->IsA(APBAutoMissileLauncher::StaticClass())){
                            const auto* h=static_cast<APBAutoMissileLauncher*>(l);
                            ServerLog("[BRT-BOT-POD] hive acquire ended ready="+std::to_string(l->IsReady())+
                                " target="+std::to_string(Valid(h->Target))+" targets="+std::to_string(h->TargetArray.Num())+
                                " hits="+std::to_string(h->HitTargetArray.Num())+" traced="+std::to_string(h->TracedArray.Num()));
                        }
                        if(l->IsDeloyingOrDeployed())l->OnUndeploy(true);
                        auto& cooldown=slot->ready[l==vehicle->LeftLauncher?0:1];
                        cooldown=(std::max)(cooldown,now+std::chrono::seconds(5));
                        slot->preparing={};
                    }
                }
                break;
            }
            if(!present)slot->preparing={};
        }
        const bool hasMedical=(Valid(vehicle->LeftLauncher) && brt::bot_pod::Classify(vehicle->LeftLauncher->Class->GetName())==brt::bot_pod::Kind::Medical) ||
                              (Valid(vehicle->RightLauncher) && brt::bot_pod::Classify(vehicle->RightLauncher->Class->GetName())==brt::bot_pod::Kind::Medical);
        bool medicalDeploy=false;
        if((now>=slot->nextMedical || (slot->preparing.serial && hasMedical)) && now>=slot->next) {
            slot->nextMedical=now+std::chrono::seconds(2);
            auto active=[&](AActor* actor)->APBMedicine* {
                if(!Valid(actor) || actor->IsActorBeingDestroyed())return nullptr;
                auto* st=static_cast<APBMedicine*>(actor);
                return brt::bot_medical::Active(st->bScanSwitch,st->bIsDisabled,
                    Friendly(pawn->PBPlayerState,st->OwnerPlayerState),st->ScanDistance) ? st : nullptr;
            };
            auto inStation=[&](APBCharacter* who) {
                if(!queried){UGameplayStatics::GetAllActorsOfClass(world,APBMedicine::StaticClass(),&stations);queried=true;}
                for(auto* actor:stations)if(auto* st=active(actor))
                    if(brt::bot_medical::Covers(who->GetDistanceTo(st),st->ScanDistance))return true;
                return false;
            };
            auto* patient=UntreatedPatient(world,pawn,hasMedical,inStation);
            // 伤员未覆盖，但携带者站在已有站点旁：离开重叠位置后再考虑投站。
            const bool carrierCovered=patient && patient!=pawn && (pawn->bIsFixingAirtightnessByMedStation || inStation(pawn));
            const auto action=brt::bot_medical::Decide(hasMedical,patient!=nullptr,carrierCovered,
                brt::bot_pod::Damaged(pawn->GetAirTightnessPercentage()),!visible && now>=slot->nextSeek);
            medicalDeploy=action==brt::bot_medical::Support::Deploy;
            if(action==brt::bot_medical::Support::Approach && ai->LineOfSightTo(patient,{},false)){
                slot->nextSeek=now+std::chrono::seconds(6);
                const auto result=ai->MoveToActor(patient,0,false,false,true,{},false);
                if(result!=EPathFollowingRequestResult::Failed)ServerLog("[BRT-BOT-POD] untreated teammate move accepted");
            }
            if(patient==pawn && !visible && now>=slot->nextSeek){
                APBMedicine* best=nullptr;float dist=5000;
                for(auto* actor:stations)if(auto* st=active(actor)){
                    const float d=pawn->GetDistanceTo(st);
                    if(d<dist && ai->LineOfSightTo(st,{},false)){best=st;dist=d;}
                }
                if(best){
                    slot->nextSeek=now+std::chrono::seconds(6);
                    const auto result=ai->MoveToActor(best,best->ScanDistance*0.65f,false,false,true,{},false);
                    if(result!=EPathFollowingRequestResult::Failed)ServerLog("[BRT-BOT-POD] friendly medical station move accepted");
                }
            }
        }
        if(now<slot->next || !quiet)continue;
        APBLauncher* launchers[]={vehicle->LeftLauncher,vehicle->RightLauncher};
        int medical=-1;
        if(medicalDeploy)for(int n=0;n<2;++n)
            if(Valid(launchers[n]) && brt::bot_pod::Classify(launchers[n]->Class->GetName())==brt::bot_pod::Kind::Medical)medical=n;
        const int first=brt::bot_pod::FirstSlot(slot->lastSlot,medicalDeploy,medical);
        for(int n=0;n<2;++n){
            const int side=(first+n)%2; auto* l=launchers[side];
            if(now<slot->ready[side] || !CanUse(l) || l->GetOwnerPawn()!=pawn)continue;
            const auto kind=brt::bot_pod::Classify(l->Class->GetName());
            const bool recon=kind==brt::bot_pod::Kind::Recon;
            if(recon && (teamSlot<0 || now<nextTeamRecon[teamSlot] || slot->hook.serial || flanking ||
               !brt::bot_pod::ReconWindow(sensed,mark.has_value(),quiet,medicalDeploy || wounded,unseen)))continue;
            if(kind==brt::bot_pod::Kind::Defence && aimed)continue;
            if(kind==brt::bot_pod::Kind::Medical && (aimed || !medicalDeploy))continue;
            auto id = Id(l);
            if(id.serial<=0 || (slot->preparing.serial && !(id==slot->preparing)))continue;
            if(kind==brt::bot_pod::Kind::Hive && visible && l->IsStandby() && !slot->preparing.serial){
                slot->preparing=id;slot->hiveDeadline=now+std::chrono::seconds(4);
                slot->ready[side]=now+std::chrono::milliseconds(400);
                l->OnDeploy(true); ServerLog("[BRT-BOT-POD] hive acquire requested"); break;
            }
            const bool lock=kind==brt::bot_pod::Kind::Hive && HiveReady(l,pawn,ai);
            if(!recon && !brt::bot_pod::Activate(kind,kind==brt::bot_pod::Kind::Hive?lock:visible,aimed,lock,medicalDeploy,false))continue;
            if(recon || kind==brt::bot_pod::Kind::Medical || kind==brt::bot_pod::Kind::Defence){
                if(l->IsStandby() && !slot->preparing.serial){
                    slot->preparing=id;slot->hiveDeadline=now+std::chrono::seconds(4);
                    l->OnDeploy(true);ServerLog("[BRT-BOT-POD] deploy requested id="+l->SavedData.ID.ToString());
                    break;
                }
                if(!l->IsReady())continue;
            }
            slot->lastSlot=side;
            slot->ready[side]=now+std::chrono::seconds(brt::bot_pod::Cooldown(kind));
            slot->next = now + std::chrono::seconds(2);
            slot->ammo = l->Magazine.AmmoInClip;
            if(recon){
                nextTeamRecon[teamSlot]=now+std::chrono::seconds(9);
                slot->hiveDeadline=now+std::chrono::milliseconds(600);
                // AI 没有客户端按键或发布弹体，使用原生服务端发射事件。
                slot->watches[side]={id,now,slot->ammo,slot->ammo,1};
                ServerLog("[BRT-BOT-POD] scouting launch requested");
                l->ServerOnFire();
                break;
            }
            slot->held = id;
            slot->release = now + std::chrono::milliseconds(450);
            if(slot->preparing==id)slot->hiveDeadline=slot->release;
            l->OnPressed();
            break;
        }
    }
}
}
