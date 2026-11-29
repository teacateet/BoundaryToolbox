#include "../BotAimCorrection.hpp"
#include <cassert>
#include <cmath>

using brt::bot_aim::Correction;
int main(){
    unsigned events=0, clean=0;
    for(unsigned encounter=0;encounter!=100;++encounter){
        Correction correction;
        correction.Begin(244,encounter,100,20);
        const auto first=correction.Sample(300,20,2300);
        if(!correction.targetShots){assert(first.yaw==0);++clean;continue;}
        ++events;
        assert(correction.targetShots>=2 && correction.targetShots<=4);
        for(unsigned fired=1;fired<correction.targetShots;++fired){
            const auto next=correction.Sample(300+100*fired,20-fired,2300);
            assert(first.yaw*next.yaw>0 && std::abs(first.yaw)>std::abs(next.yaw));
        }
        assert(correction.Sample(900,20-correction.targetShots,2300).yaw==0);
        assert(correction.Sample(2200,20,2300).yaw==0);
        assert(correction.Sample(700,21,2300).yaw==0);
    }
    assert(events>=20 && events<=47 && clean+events==100);
}
