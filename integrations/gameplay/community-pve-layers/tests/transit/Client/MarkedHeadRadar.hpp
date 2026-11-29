#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace SDK {
struct Obj{bool valid=true;}; struct AActor:Obj{};
struct FKey{int KeyName{};};
template<class V> struct TArray:std::vector<V>{int Num()const{return int(this->size());}};
struct APBCharacter; struct APlayerController:Obj{
    APBCharacter* pawn{};bool local=true;int pressed{};
    bool IsLocalPlayerController(){return local;}
    auto* K2_GetPawn(){return pawn;}
    bool WasInputKeyJustPressed(FKey k){return k.KeyName==pressed;}
};
struct APBCharacter:AActor{
    APlayerController* pc{};bool alive=true,scope=true;std::string level="OSS";int actors=2,overlap=0;
    APlayerController* GetController(){return pc;} bool IsAlive(){return alive;}
    void GetOverlappingActors(TArray<AActor*>* out,int){out->resize(overlap);}
};
struct APBExpressTransit{static int StaticClass(){return 1;}};
struct UGameplayStatics{
    struct Name{std::string name;auto ToString(){return name;}};
    static Name GetCurrentLevelName(APBCharacter* p,bool){return {p->level};}
    static void GetAllActorsOfClass(APBCharacter* p,int,TArray<AActor*>* out){out->resize(p->actors);}
};
enum class EPBInteractionEventType{AttachExpressTransit,DetachExpressTransit,Other};
struct UPBInteractionConfig:Obj{EPBInteractionEventType InteractionEventType=EPBInteractionEventType::Other;};
struct UPBInteractionManager:Obj{
    UPBInteractionConfig* config{};static int StaticClass(){return 2;} auto* GetPrimaryInteraction(){return config;}
};
struct UPBOptions:Obj{
    TArray<FKey> keys; static int StaticClass(){return 3;} auto GetKeysFromActionName(int){return keys;}
};
struct USubsystemBlueprintLibrary{
    inline static UPBInteractionManager interaction{}; inline static UPBOptions options{};
    static Obj* GetLocalPlayerSubSystemFromPlayerController(APlayerController*,int){return &interaction;}
    static Obj* GetEngineSubsystem(int){return &options;}
};
struct UKismetStringLibrary{static int Conv_StringToName(const wchar_t* s){return std::wstring(s)==L"F"?70:99;}};
struct UKismetInputLibrary{static bool Key_IsValid(FKey k){return k.KeyName!=0;}};
struct UKismetSystemLibrary{
    template<class T>static bool IsValid(T* t){return t && t->valid;}
    struct Saved{std::wstring ToWString(){return std::filesystem::current_path().wstring();}};
    static Saved GetProjectSavedDirectory(){return {};}
};
}
namespace BrtSparrowReticle{
struct Instance{SDK::Obj* p;explicit Instance(SDK::Obj* o):p(o){} auto* Resolve(){return p;}};
inline bool Event(std::string_view a,std::string_view b){return a==b;}
}
namespace BrtHeadRadar{inline bool InScope(SDK::APBCharacter* p){return p->scope;}}
