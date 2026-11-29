#include "../BotRoute.hpp"
#include <cassert>
#include <limits>
using namespace brt::bot_route;
int main(){
    // 空走廊中轴没有表面，两侧舱壁可以提供向前的锚点。
    for(auto goal:{Vec{1,0,0},Vec{0,0,1},Vec{-2,4,-1}}){
        auto rays=Rays(goal);auto f=Unit(goal);
        for(auto r:rays){assert(std::abs(Dot(r,r)-1)<.0001f);assert(Dot(f,r)>.95f);}
        assert(Dot(rays[1],rays[2])<.83f && Dot(rays[3],rays[4])<.83f);
        auto score=[](float progress,float lateral){return Score(progress,lateral*lateral,3000,2600,100);};
        assert(score(1800,400)>0 && score(1800,400)>score(1800,550));
        assert(score(-1800,100)<0 && score(1800,1200)<0 && score(500,0)<0);
        assert(score(2800,0)<0 && score(2500,750)<0);
        assert(Score(1800,0,1700,3000,0)<0 && Score(1800,0,2000,2100,1600)<0);
        assert(Score(std::numeric_limits<float>::quiet_NaN(),0,2000,2100,0)<0);
    }
}
