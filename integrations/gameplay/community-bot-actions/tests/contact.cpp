#include "../BotContact.hpp"
#include <cassert>
using namespace brt::bot_contact;
int main(){
    constexpr uint64_t A=1,B=2;
    constexpr Difficulty modes[]={Difficulty::Easy,Difficulty::Normal,Difficulty::Hard};
    constexpr int first[]={800,600,400};
    for(int i=0;i<3;++i){
        Contact s;
        const auto see=[&](uint64_t id,int ms,bool visible){return s.Observe(id,ms,visible,100,modes[i]);};
        assert(see(A,0,false)==Decision::Investigate);
        for(int t=0;t<first[i];t+=200) assert(see(A,t,true)==Decision::Confirm);
        for(int t=first[i];t<=3000;t+=200) assert(see(A,t,true)==Decision::Engage);
        assert(see(A,3200,false)==Decision::Investigate);
        assert(see(A,3400,true)==Decision::Engage);
        assert(see(A,3600,false)==Decision::Investigate);
        assert(see(A,4400,true)==Decision::Confirm);
        for(int t=4600;t<4400+first[i];t+=200) assert(see(A,t,true)==Decision::Confirm);
        assert(see(A,4400+first[i],true)==Decision::Engage);
        assert(see(B,4600+first[i],true)==Decision::Confirm);
    }
}
