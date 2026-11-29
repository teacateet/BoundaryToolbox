#include "BrtInventory/TransitJournal.hpp"
#include <cassert>
using namespace SDK;
std::vector<std::string> read(const char* name){
    std::ifstream f(std::filesystem::path("Logs")/name);std::vector<std::string> out;
    for(std::string line;std::getline(f,line);)out.push_back(line);return out;
}
int main(){
    using namespace std::chrono;
    APlayerController pc;APBCharacter p;pc.pawn=&p;p.pc=&pc;
    auto& options=USubsystemBlueprintLibrary::options;
    auto& mgr=USubsystemBlueprintLibrary::interaction;
    options.keys.push_back({77}); // 改绑：F 仍可诊断，但不能算作滑索动作。
    auto step=[&](int ms){brt::transit::Tick(&p,"ReceiveTick",brt::transit::Clock::time_point{}+milliseconds(ms));};
    p.scope=false;pc.pressed=70;step(1000);assert(!std::filesystem::exists("Logs"));
    p.scope=true;pc.pressed=0;step(3100);
    pc.pressed=70;step(3110);pc.pressed=0;step(3750);
    auto rows=read("BRT-transit-OSS.log");
    assert(rows.size()==3 && rows[0].find("sample=scope")!=std::string::npos && rows[1].find("sample=press")!=std::string::npos);
    assert(rows[1].find("mapped=1 f-bound=0 f-edge=1 action-edge=0")!=std::string::npos);
    assert(rows[2].find("sample=follow attempt=1")!=std::string::npos);
    UPBInteractionConfig cfg;cfg.InteractionEventType=EPBInteractionEventType::AttachExpressTransit;
    mgr.config=&cfg;p.overlap=1;step(4050);
    pc.pressed=77;step(4250);pc.pressed=0;cfg.InteractionEventType=EPBInteractionEventType::DetachExpressTransit;step(4900);
    rows=read("BRT-transit-OSS.log");assert(rows.size()==5);
    assert(rows[3].find("overlap=1 prev=attach primary=attach")!=std::string::npos);
    assert(rows[3].find("f-edge=0 action-edge=1")!=std::string::npos);
    assert(rows[4].find("primary=detach")!=std::string::npos);
    pc.local=false;pc.pressed=77;step(5400);assert(read("BRT-transit-OSS.log").size()==5);
    pc.local=true;p.level="DataCenter";p.actors=8;p.overlap=0;mgr.config=nullptr;pc.pressed=70;step(7500);
    const auto dc=read("BRT-transit-DataCenter.log");assert(dc.size()==1);
    assert(dc[0].find("map=DataCenter sample=press attempt=1 actors=8 overlap=0 prev=unknown primary=none")!=std::string::npos);
    brt::transit::Tick(&p,"NotifyBeKilled",brt::transit::Clock::time_point{}+milliseconds(7650));
    pc.pressed=0;step(8400);const auto respawn=read("BRT-transit-DataCenter.log");
    assert(respawn.size()==2 && respawn.back().find("sample=scope")!=std::string::npos);
}
