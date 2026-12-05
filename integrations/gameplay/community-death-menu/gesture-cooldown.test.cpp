#include "DeathMenu.hpp"
#include <iostream>
using namespace BrtDeathMenu;
using namespace std::chrono_literals;

int main() {
    int failed{};
    auto test=[&](const char* name, int scenario, bool shouldOpen) {
        int controller{}, state{}, layout{}, leave{}, other{};
        Frame f{};
        f.controller=&controller; f.state=&state; f.layout=&layout; f.deaths=1; f.keySampled=true;
        Gesture g;
        auto sample=[&](int ms){return g.Observe(f,Time{}+std::chrono::milliseconds(ms));};
        sample(0);
        f.prompt=&leave; f.kind=Prompt::Leave; f.regularMenuOpen=true;
        f.pressed=true; f.down=true;
        sample(10);
        f.pressed=false; f.down=false;
        sample(20);
        if(scenario==1) {f.prompt=&other; sample(2200); f.prompt=&leave;}
        if(scenario==2) {f.kind=Prompt::Other; sample(2200); f.kind=Prompt::Leave;}
        if(scenario==3) {f.down=true; sample(2200);}
        if(scenario==4) {++f.deaths; sample(2200);}
        if(scenario==5) {f.menuInFront=true; sample(2200); f.menuInFront=false;}
        bool noAction=sample(3300)==Action::None;
        f.canSelect=true;
        noAction &= sample(3500)==Action::None;
        f.pressed=scenario!=3; f.down=true;
        auto action=sample(3510);
        f.pressed=false; f.down=false; f.prompt=nullptr; f.kind=Prompt::None; f.regularMenuOpen=false;
        auto after=sample(3520);
        bool ok=noAction && action==(shouldOpen?Action::Back:Action::None)
            && after==(shouldOpen?Action::OpenRoles:Action::None) && sample(3530)==Action::None;
        std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n"; failed+=!ok;
    };
    test("a deliberate second Escape retries the same death prompt after the cooldown",0,true);
    test("a second prompt revokes the retry",1,false);
    test("reusing the widget for another action revokes the retry",2,false);
    test("a held key cannot retry",3,false);
    test("a later death cannot inherit the retry",4,false);
    test("intervening menu takes ownership",5,false);
    return failed?1:0;
}