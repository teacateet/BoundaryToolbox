#include "../BotPodPolicy.hpp"
#include <cassert>
#include <limits>
using namespace brt::bot_pod;
int main(){
    assert(Classify("PBGrenadeLauncher_CQB_BP_C")==Kind::Direct);
    assert(Classify("PBDeployableADSLauncher_BP_C")==Kind::Defence);
    assert(Classify("APBAutoMissileLauncher_BP_C")==Kind::Hive);
    assert(Classify("PBMedStationLauncher_BP_C")==Kind::Medical);
    assert(Classify("PBSensorLauncher_BP_C")==Kind::Recon);
    assert(Classify("PBSnapshotGrenadeLauncher_BP_C")==Kind::Recon);
    assert(Classify("APBAutoMissileLauncher_Direct_BP_C")==Kind::Unsupported);
    assert(Classify("Unknown")==Kind::Unsupported);
    for(int mask=0;mask<32;++mask){
        bool seen=mask&1,aim=mask&2,lock=mask&4,injured=mask&8,covered=mask&16;
        assert(Activate(Kind::Direct,seen,aim,lock,injured,covered)==(seen&&aim));
        assert(Activate(Kind::Defence,seen,aim,lock,injured,covered)==seen);
        assert(Activate(Kind::Hive,seen,aim,lock,injured,covered)==(seen&&lock));
        assert(Activate(Kind::Medical,seen,aim,lock,injured,covered)==(injured&&!covered));
        assert(!Activate(Kind::Unsupported,seen,aim,lock,injured,covered));
    }
    assert(Damaged(0.0f));assert(Damaged(0.74f));assert(!Damaged(0.75f));assert(!Damaged(1.0f));
    assert(!Damaged(-1.0f));assert(!Damaged(std::numeric_limits<float>::quiet_NaN()));
    assert(!ReconWindow(false,false,true,false,2499));
    for (int mask=0;mask<16;++mask)
        assert(ReconWindow(mask&1,mask&2,!(mask&4),mask&8,2500)==(mask==0));
    assert(LongRoute(1600.f*1600.f,100.f*100.f,1600,160000));
    assert(!LongRoute(800.f*800.f,100.f*100.f,800,80000));
    assert(!LongRoute(1600.f*1600.f,100.f*100.f,-1600,160000));
    assert(!LongRoute(1600.f*1600.f,100.f*100.f,1600,0));
    assert(LongRoute(1600.f*1600.f,0,1600,0));
    assert(!LongRoute(1600.f*1600.f,0,0,0));
    assert(!WorldPoint(0,0,std::numeric_limits<float>::max()));
    assert(!WorldPoint(0,std::numeric_limits<float>::quiet_NaN(),0));
    assert(WorldPoint(-32000,1200,150));
    // 巡逻目标已到，但新的寻站导航已开始；不能沿用旧目标或停止跑动。
    assert(ChooseRoute(true,true,true)==RouteSource::Navigation);
    assert(ChooseRoute(true,true,false)==RouteSource::None);
    assert(ChooseRoute(true,false,true)==RouteSource::Blackboard);
    assert(ChooseRoute(false,false,true)==RouteSource::Navigation);
    assert(ChooseRoute(false,false,false)==RouteSource::None);
    // 一段长路只按下一次；经过旧版 1.7 秒上限不松手，到转角／近目标才松手。
    bool held=false; int presses=0,releases=0;
    for(int tick=0;tick<=50;++tick){
        const float d=3300.f-60.f*tick;auto input=FastMove(held,false,true,d*d);
        if(input==RunInput::Press){held=true;++presses;}
        if(input==RunInput::Release){held=false;++releases;}
    }
    assert(presses==1 && releases==1 && !held);
    assert(FastMove(true,true,true,2000.f*2000.f)==RunInput::Release);
    assert(FastMove(true,false,false,2000.f*2000.f)==RunInput::Release);
    assert(UsefulAnchor(1500,2400,1700) && !UsefulAnchor(1800,2400,1700) && !UsefulAnchor(700,2400,1700));
    assert(AlignedForModule(1200.f*1200.f,1000) && !AlignedForModule(1200.f*1200.f,-1000));
    assert(!ReleaseGrapple(false,false,1200.f*1200.f) && ReleaseGrapple(false,false,250.f*250.f));
    assert(ReleaseGrapple(true,false,1200.f*1200.f) && ReleaseGrapple(false,true,1200.f*1200.f));
    for(int n=0;n<=12;++n){
        assert(Specialists(true,n) <= 3 && (n<=1 ? Specialists(true,n)==0 : Specialists(true,n)<n));
        assert(Specialists(false,n)==(n>=2 ? 1 : 0));
    }
    assert(Specialists(true,2)==1 && Specialists(true,3)==2 && Specialists(true,4)==3);
    // 半分钟持续交战，两个可用槽都能连续行动，各自保留自己的冷却。
    int until[2]{},last=-1,acts[2]{},gate=0;
    Kind kinds[2]={Kind::Defence,Kind::Direct};
    for(int t=0;t<=30;++t)if(t>=gate){
        int first=FirstSlot(last,false,-1);
        for(int n=0;n<2;++n){int side=(first+n)%2;if(t<until[side])continue;
            ++acts[side];until[side]=t+Cooldown(kinds[side]);last=side;gate=t+2;break;}
    }
    assert(acts[0]>=3 && acts[1]>=2);
    assert(FirstSlot(0,true,0)==0 && FirstSlot(1,true,1)==1);
}
