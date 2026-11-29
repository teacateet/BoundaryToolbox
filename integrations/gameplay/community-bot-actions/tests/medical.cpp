#include "../BotMedical.hpp"
#include <cassert>
#include <cmath>
#include <initializer_list>
using namespace brt::bot_medical;
struct Patient { float x,pressure;bool receiving=false; };
struct Station { float x,radius;bool scans=true,disabled=false,friendly=true; };
Support scenario(Patient carrier,std::initializer_list<Patient> teammates,
                 std::initializer_list<Station> stations,bool safe=true,bool equipped=true) {
    auto covered=[&](const Patient* who){
        for(auto st:stations)if(Active(st.scans,st.disabled,st.friendly,st.radius) &&
            Covers(std::abs(who->x-st.x),st.radius))return true;
        return false;
    };
    PatientChoice<const Patient*> choice;
    choice.Consider(&carrier,0,carrier.pressure,carrier.receiving,covered);
    for(auto& mate:teammates)choice.Consider(&mate,std::abs(mate.x-carrier.x),mate.pressure,mate.receiving,covered);
    return Decide(equipped,choice.patient!=nullptr,carrier.receiving || covered(&carrier),
                  brt::bot_pod::Damaged(carrier.pressure),safe);
}
int main(){
    Patient carrier{0,1},wounded{600,.4f},beingHealed{600,.4f,true},otherWound{900,.3f};
    Station byPatient{600,200},byCarrier{0,200};
    assert(scenario(carrier,{wounded},{byPatient})==Support::None);
    assert(scenario(carrier,{beingHealed},{})==Support::None);
    assert(scenario(carrier,{wounded},{byCarrier})==Support::Approach);
    assert(scenario(carrier,{wounded},{byCarrier},false)==Support::None);
    assert(scenario({0,.4f,true},{wounded},{byCarrier})==Support::None);
    assert(scenario(carrier,{beingHealed,otherWound},{byPatient})==Support::Deploy);
    assert(scenario(carrier,{wounded,otherWound},{byPatient})==Support::Deploy);
    assert(scenario(carrier,{otherWound,wounded},{byPatient})==Support::Deploy);
    assert(scenario(carrier,{{800,.4f}},{byPatient})==Support::None);
    assert(scenario(carrier,{{1001,.4f}},{})==Support::None);
    assert(scenario(carrier,{wounded},{{600,200,false},{600,200,true,true},{600,200,true,false,false}})==Support::Deploy);
    assert(scenario({0,.1f},{},{})==Support::Deploy);
    assert(scenario({0,.1f},{},{byCarrier})==Support::None);
    assert(scenario(carrier,{wounded},{},true,false)==Support::None);
}
