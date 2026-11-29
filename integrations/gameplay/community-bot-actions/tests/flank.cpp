#include "../BotFlank.hpp"
#include <cassert>

using brt::bot_flank::Progress;
using brt::bot_flank::Score;
using brt::bot_route::Vec;
int main(){
    const Vec cover{0,0,0}, contact{3000,0,0}, helper{0,150,0};
    assert(Score(helper,cover,contact,{1500,1400,0})>0);
    assert(Score(helper,cover,contact,{1500,-1400,0})>0);
    assert(Score(helper,cover,contact,{1500,0,1400})>0);
    assert(Score(helper,cover,contact,{1700,0,0})<0);
    assert(Score(helper,cover,contact,{3000,750,0})<0);
    assert(Score(helper,cover,contact,{6000,1400,0})<0);
    assert(Score(helper,cover,contact,{-1400,1400,0})<0);
    assert(Score({0,1400,0},cover,contact,{1500,1450,0})<0);
    assert(Progress({0,0,0},{1500,0,0},{450,0,0})==450);
    assert(Progress({0,0,0},{1500,0,0},{0,450,0})<0);
}
