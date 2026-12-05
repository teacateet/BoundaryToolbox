#include "../BotObjectiveRoute.hpp"
#include <cassert>
#include <iostream>
#include <vector>
using namespace brt::objective;
struct Box { Vec lo,hi; };
static bool clear(Vec a,Vec b,const std::vector<Box>& boxes) {
    for(const auto& box:boxes){
        const float start[]={a.x,a.y,a.z},end[]={b.x,b.y,b.z};
        const float low[]={box.lo.x,box.lo.y,box.lo.z},high[]={box.hi.x,box.hi.y,box.hi.z};
        float enter=0,leave=1;
        for(int i=0;i<3;++i){
            float v=end[i]-start[i];
            if(std::abs(v)<.0001f){if(start[i]<low[i]||start[i]>high[i]){enter=2;break;}continue;}
            float l=(low[i]-start[i])/v,h=(high[i]-start[i])/v;
            if(l>h)std::swap(l,h);
            enter=std::max(enter,l);leave=std::min(leave,h);
        }
        if(enter<=leave)return false;
    }
    return true;
}
static void run(Vec src,Vec dst,std::vector<Box> boxes,bool expectResult) {
    Planner planner; Vec at=src;
    for(int i=0;i<1000 && Distance(at,dst)>5;++i){
        int traces=0;
        auto path=planner.Next(at,dst,240,[&](Vec a,Vec b){++traces;return clear(a,b,boxes);});
        assert(traces<=29);
        if(planner.exhausted)break;
        if(!path)continue;
        assert(clear(at,*path,boxes));
        const auto delta=Plus(*path,Scale(at,-1));const auto length=Distance(*path,at);
        at=Plus(at,Scale(delta,std::min(length,88.f)/std::max(.01f,length)));
    }
    assert((Distance(at,dst)<=5)==expectResult);
}
int main(){
    run({0,0,0},{2000,0,0},{},true);
    run({0,0,0},{2000,0,0},{{{300,-350,-8000},{600,350,8000}}},true);
    run({0,0,0},{0,0,1500},{{{-1000,-2000,200},{300,2000,600}}},true);
    // 三面舱壁加天花和地板，必须先背离目标寻找身后的开口。
    run({0,0,0},{1200,0,0},{{{100,-370,-2000},{360,370,2000}},{{-220,110,-2000},{100,370,2000}},{{-220,-370,-2000},{100,-110,2000}}},true);
    run({0,0,0},{2000,0,0},{{{-5,-5,-5},{5,5,5}}},false);
    Planner p; auto yes=[](Vec,Vec){return true;};
    assert(p.Next({},{0,36,0},240,yes)->y==36);
    assert(p.Next({},{500,12,0},240,yes)->x==500);
    std::cout<<"PASS: open, horizontal detour, vertical detour, retreat around enclosure, sealed, moving objective\n";
}
