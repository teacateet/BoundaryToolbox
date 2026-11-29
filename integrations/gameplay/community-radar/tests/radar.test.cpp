#include "SparrowReticle.hpp"
#include "MarkedHeadRadar.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
using namespace SDK;
namespace Radar=BrtHeadRadar;
using Node=UUMG_MinimapNode_C;
using Map=UUMG_HelmetHUD_MiniMap_C;
int passed=0, failed=0;
void check(const char* group,bool value) {
    std::printf("%s %s\n",value?"PASS":"FAIL",group);
    if(value)++passed;else ++failed;
}
struct Seen {
    UTexture2D texture; APBCharacter pawn; UPBDynamicMarkableComponent key; UPBIndicator head;
    Seen(APlayerController& pc,FVector at) {
        key.MiniMapTexture=&texture;head.RelatedMarkable=&key;head.WorldLocation=at;
        pawn.TeamID=1;pawn.MarkableComponent=&key;key.owner=&pawn;pawn.at=at;
        head.owner=&pc;head.viewport=true;
    }
};
struct Scene {
    APlayerController player,otherPlayer; APBCharacter_BP_C pawn,otherPawn;
    UCanvasPanel panel,elsewhere; Map hud; GameMode mode; APBGameState state; UPBMarkerManager marks;
    Seen first{player,{100,0,0}},second{player,{-150,0,0}}; Radar::View view;
    Scene() {
        UWidgetBlueprintLibrary::made.clear();UWidgetBlueprintLibrary::available.clear();
        player.pawn=&pawn;pawn.controller=&player;otherPlayer.pawn=&otherPawn;otherPawn.controller=&otherPlayer;
        hud.owner=&player;hud.viewport=true;hud.OnwerCharacter=&pawn;hud.MiniMapNodeContainer=&panel;
        panel.parent=&hud;state.GameModeClass.mode=&mode;UGameplayStatics::state=&state;
        USubsystemBlueprintLibrary::manager=&marks;UWidgetBlueprintLibrary::available.push_back(&hud);
        marks.IndicatorMap.Put(&first.key,&first.head);
    }
    FPBMiniMapIconInfo icon(const Seen& target) const {
        FPBMiniMapIconInfo value;
        value.bMarked=true;value.Texture=target.key.MiniMapTexture;value.WorldLocation=target.pawn.at;
        value.position=hud.Get2DPositionByLocation(value.WorldLocation);
        return value;
    }
    void pass() {
#ifndef RADAR_BASELINE
        view.Pass(&pawn,&player,&hud,&marks);
#endif
    }
    int added() const {
        int count=0;
        for(const auto& w:UWidgetBlueprintLibrary::made)if(w->valid && w->parent==&panel && w->visible && w->opacity>0)++count;
        return count;
    }
    Node* only() const {
        if(added()!=1)return nullptr;
        for(const auto& dot:UWidgetBlueprintLibrary::made)if(dot->valid && dot->parent==&panel)return dot.get();
        return nullptr;
    }
    void native(Node& node) {
        node.parent=&panel;node.owner=&player;node.MiniMapIconInfo=icon(first);hud.DrewMap.push_back(&node);
    }
    void event(APBCharacter* actor,std::string_view name) {
#ifndef RADAR_BASELINE
        Radar::OnCharacter(actor,name);
#endif
    }
};
void visibleAndNative() {
    Scene s;s.pass();
    check("visible_head_empty_native_tables",s.added()==1);
    auto* original=s.only();
    if(original) {auto value=original->MiniMapIconInfo;check("project_from_visible_head",value.Texture==&s.first.texture && value.position.X==0.55f);}
    else check("project_from_visible_head",false);
    s.marks.VisionMarkedMap.Put(&s.first.key,&s.first.head);s.marks.ForceMarkedMap.Put(&s.first.key,&s.first.head);
    s.pass();check("same_target_three_lists_one_node",s.added()==1 && s.only()==original && original && original->updates==2);
    Node stock;s.native(stock);s.pass();
    check("stock_takes_over_and_stays_attached",s.added()==0 && stock.parent==&s.panel);
    s.hud.DrewMap.clear();s.pass();check("stock_released_fallback_returns",s.added()==1);
}
void elevations() {
    Scene s;
    s.pawn.at={100,0,250};
    s.first.pawn.at={100,100,800};
    auto stale=s.icon(s.first);stale.Size={42,-400};s.hud.LastCaptureInfoNodeMap.Put(&s.first.key,stale);
    s.pass();auto* node=s.only();
    check("above_uses_current_signed_height_preserving_other_style",node && node->MiniMapIconInfo.Size.Y==550 && node->MiniMapIconInfo.Size.X==42);
    s.first.pawn.at.Z=-300;s.pass();
    check("same_node_tracks_below_plane",node && s.only()==node && node->MiniMapIconInfo.Size.Y==-550);
    s.first.pawn.at.Z=250;s.pass();
    check("crossing_plane_resets_line_on_same_node",node && s.only()==node && node->MiniMapIconInfo.Size.Y==0);
    s.pawn.up={0,-1,0};s.pass();
    check("rolled_pilot_measures_against_helmet_plane",node && s.only()==node && node->MiniMapIconInfo.Size.Y==-100);
    s.pawn.up={0,1,0};s.pass();
    check("reversed_roll_reverses_elevation_without_respawn",node && s.only()==node && node->MiniMapIconInfo.Size.Y==100);
    // 同一水平投影和职业纹理也可能是上下两人。原生控件不可冒领另一人的标记。
    s.pawn.up={0,0,1};s.first.pawn.at.Z=-300;
    Node native;s.native(native);native.MiniMapIconInfo.WorldLocation.Z=800;native.MiniMapIconInfo.Size.Y=550;s.pass();
    check("native_marker_at_other_height_does_not_hide_fallback",s.only() && s.only()->MiniMapIconInfo.Size.Y==-550 && native.parent==&s.panel);
    native.MiniMapIconInfo=s.icon(s.first);native.MiniMapIconInfo.Size.Y=-550;s.pass();
    check("native_same_height_takes_over_line_and_dot",s.added()==0 && native.parent==&s.panel);
}
void poolAndVisibility() {
    Scene s;Node n;s.native(n);n.parent=&s.elsewhere;s.pass();
    check("pooled_node_does_not_cover",s.added()==1 && n.parent==&s.elsewhere);
    n.parent=&s.panel;s.hud.NotUsedWidgetArray.push_back(&n);s.pass();
    check("stock_listed_in_pool_does_not_cover",s.added()==1);
    s.hud.NotUsedWidgetArray.clear();n.visible=false;s.pass();check("hidden_stock_does_not_cover",s.added()==1);
    n.visible=true;n.opacity=0;s.pass();check("transparent_stock_does_not_cover",s.added()==1);
    n.opacity=1;n.valid=false;s.pass();check("invalid_stock_does_not_cover",s.added()==1);
    n.valid=true;n.owner=&s.otherPlayer;s.pass();check("foreign_viewer_stock_does_not_cover",s.added()==1);
    if(auto* old=s.only()){old->serial++;old->parent=&s.elsewhere;}
    s.pass();check("recycled_widget_gets_new_generation",s.added()==1 && UWidgetBlueprintLibrary::made.size()>=2);
}
void rejectAndRecover() {
    Scene s;s.pass();s.first.key.clear=false;s.pass();check("occluded_target_retracted",s.added()==0);
    s.first.key.clear=true;s.pass();check("visible_again_restored",s.added()==1);
    s.first.head.MarkedStatus=EPBMarkedStatus::None;s.pass();check("expired_mark_retracted",s.added()==0);
    s.first.head.MarkedStatus=EPBMarkedStatus::VisionMark;s.first.pawn.at={0,0,1001};s.pass();check("unconfirmed_contact_uses_vertical_range",s.added()==0);
    s.first.pawn.at={1000,0,0};s.pass();check("range_boundary_inclusive",s.added()==1);
    s.first.head.owner=&s.otherPlayer;s.pass();check("foreign_head_retracted",s.added()==0);
    s.first.head.owner=&s.player;s.first.head.Camp=EPBCamp::Friend;s.pass();check("friendly_head_is_not_an_enemy_mark",s.added()==0);
    s.first.head.Camp=EPBCamp::Enemy;s.first.head.bIsDying=true;s.pass();check("dying_mark_excluded",s.added()==0);
    s.first.head.bIsDying=false;s.first.head.parent=&s.elsewhere;s.elsewhere.opacity=0;s.pass();check("transparent_head_parent_excluded",s.added()==0);
    s.elsewhere.opacity=1;s.first.head.size.X=0;s.pass();check("empty_geometry_excluded",s.added()==0);
    s.first.head.size.X=50;s.first.head.Status=EPBIndicatorStatus::Outside;s.pass();check("offscreen_head_excluded",s.added()==0);
}
void cacheAndTargets() {
    Scene s;auto old=s.icon(s.first);old.WorldLocation={-400,0,0};old.position=s.hud.Get2DPositionByLocation(old.WorldLocation);
    s.hud.LastCaptureInfoNodeMap.Put(&s.first.key,old);s.pass();
    check("old_capture_tracks_current_visible_location",s.only() && s.only()->MiniMapIconInfo.position.X==0.55f);
    s.hud.LastCaptureInfoNodeMap.Reset();s.marks.VisionMarkedMap.Put(&s.second.key,&s.second.head);
    s.marks.ForceMarkedMap.Put(&s.second.key,&s.second.head);s.pass();check("two_distinct_targets_draw_once_each",s.added()==2);
    s.marks.IndicatorMap.Reset();s.pass();check("first_removed_second_kept",s.added()==1 && s.only()->MiniMapIconInfo.Texture==&s.second.texture);
    s.marks.VisionMarkedMap.Reset();s.marks.ForceMarkedMap.Reset();s.pass();check("all_marks_removed",s.added()==0);
}
void staleMapRecord() {
    Scene s;
    auto stale=s.icon(s.first);
    stale.bMarked=false; stale.Texture=nullptr;
    stale.position={2,2};
    s.hud.MapNodeInfo.Put(&s.first.key,stale);
    s.pass();
    check("visible_mark_supersedes_unmarked_untextured_cache",s.only() && s.only()->MiniMapIconInfo.bMarked &&
          s.only()->MiniMapIconInfo.Texture==&s.first.texture && s.only()->MiniMapIconInfo.position.X==0.55f);
    s.hud.MapNodeInfo.Reset();s.hud.LastCaptureInfoNodeMap.Put(&s.first.key,stale);
    s.pass();check("previous_unmarked_capture_cannot_veto_visible_head",s.added()==1);
    s.hud.LastCaptureInfoNodeMap.Reset();stale=s.icon(s.first);stale.position={2,2};s.hud.MapNodeInfo.Put(&s.first.key,stale);
    s.pass();check("visible_mark_uses_current_head_projection",s.only() && s.only()->MiniMapIconInfo.position.X==0.55f);
    s.hud.MapNodeInfo.Reset();stale.bIsLocal=true;s.hud.MapNodeInfo.Put(&s.first.key,stale);
    s.pass();check("local_player_cache_still_excluded",s.added()==0);
    s.hud.MapNodeInfo.Reset();s.first.key.MiniMapTexture=nullptr;s.pass();
    check("no_valid_icon_keeps_map_clear",s.added()==0);
}
void lifecycle(bool enabled) {
    Scene s;
    s.hud.viewport=false;
    Map stale;
    stale.owner=&s.player;stale.MiniMapNodeContainer=&s.panel;
    UWidgetBlueprintLibrary::available.insert(UWidgetBlueprintLibrary::available.begin(),&stale);
    auto tick=[&](){std::this_thread::sleep_for(std::chrono::milliseconds(135));s.event(&s.pawn,"Actor.ReceiveTick");};
    tick();check(enabled?"supported_pve_mode":"launch_flag_absent",s.added()==(enabled?1:0));
    if(!enabled)return;
    s.event(&s.otherPawn,"NotifyBeKilled");check("other_player_death_preserves_owner",s.added()==1);
    s.event(&s.pawn,"NotifyBeKilled");check("owner_death_clears_immediately",s.added()==0);
    tick();check("death_before_state_replication_stays_cleared",s.added()==0);
    s.pawn.alive=false;s.pawn.killed=true;tick();
    s.pawn.alive=true;s.pawn.killed=false;tick();check("confirmed_respawn_restores",s.added()==1);
    s.pawn.radar=false;tick();check("signal_lost_removes_marker",s.added()==0);
    s.pawn.radar=true;tick();check("signal_recovers_before_mode_change",s.added()==1);
    s.mode.name="BP_PBGameMode_PvP_C";tick();check("mode_change_removes_marker",s.added()==0);
    s.mode.name="BP_PBGameMode_Rush_PVE_Hard_C";tick();check("hard_pve_mode_resumes",s.added()==1);
    s.player.local=false;s.event(&s.pawn,"ReceiveTick");check("control_lost_clears",s.added()==0);
    s.player.local=true;tick();s.event(&s.pawn,"ReceiveEndPlay");check("endplay_clears",s.added()==0);
}
void replicatedMarks() {
    Scene s;
    s.marks.IndicatorMap.Reset();
    APBPlayerState me, other;
    other.team=1;
    s.player.PlayerState=&me;
    s.otherPawn.TeamID=1;
    s.otherPawn.at={100,0,0};
    UPBDynamicMarkableComponent marked;
    marked.owner=&s.otherPawn;
    s.otherPawn.MarkableComponent=&marked;
    marked.MiniMapTexture=&s.first.texture;
    marked.bMarked=true;
    marked.MarkCounterArray.push_back(&other);
    s.marks.MarkedArray.push_back(&marked);
    s.pass(); check("opponent_private_mark_hidden",s.added()==0);
    marked.MarkCounterArray.push_back(&me);
    s.pass(); check("own_visible_mark_without_head",s.added()==1);
    s.player.inside=false;
    s.pass(); check("own_sight_lock_still_on_radar_after_turn",s.added()==1);
    s.player.inside=true; marked.bMarked=false;
    s.pass(); check("expired_replicated_mark_removed",s.added()==0);
    s.player.inside=false;marked.clear=false;marked.bMarkedBySensor=true;marked.SensorMarkCounterArray.push_back(&other);
    s.marks.SensorMarkedArray.push_back(&marked);
    s.pass();check("enemy_sensor_source_does_not_reveal_target",s.added()==0);
    marked.SensorMarkCounterArray.push_back(&me);s.pass();
    check("own_sensor_contact_on_radar_outside_player_sight",s.added()==1);
    s.marks.SensorMarkedArray.clear();s.pass();
    check("unrelated_registry_row_cannot_extend_sensor_contact",s.added()==0);
    marked.bSharedMarked=true;marked.SharedMarkCounterArray.push_back(&me);s.marks.SharedMarkedArray.push_back(&marked);
    s.pass();check("confirmed_shared_spot_without_head_or_camera",s.added()==1);
    marked.bSharedMarked=false;s.pass();check("revoked_shared_mark_removed",s.added()==0);
    marked.MarkCounterArray.clear();marked.SharedMarkCounterArray.clear();marked.SensorMarkCounterArray.clear();
    s.marks.MarkedArray.clear();s.marks.SharedMarkedArray.clear();s.marks.SensorMarkedArray.clear();
    APBPlayerState ai; ai.bIsABot=true;ai.team=1;
    s.marks.InfoMap.Put(&marked,{{230,0,0}});marked.MarkCounterArray.push_back(&ai);
    s.pass();check("enemy_bot_native_observation_remains_private",s.added()==0);
    ai.team=0;s.marks.InfoMap.Reset();s.marks.InfoMap.Put(&marked,{{0,0,0}});s.pass();
    check("friendly_bot_mark_uses_live_enemy_instead_of_cache_origin",
        s.only() && s.only()->MiniMapIconInfo.WorldLocation.X==100 && s.added()==1);
    ai.bIsABot=false;s.pass();check("unclassified_player_counter_cannot_borrow_bot_path",s.added()==0);
    ai.bIsABot=true;marked.MarkCounterArray.clear();marked.SharedMarkCounterArray.push_back(&ai);
    s.pass();check("friendly_bot_shared_counter_reaches_hud",s.added()==1);
    s.marks.InfoMap.Reset();s.pass();check("ai_counter_without_local_hud_contact_is_hidden",s.added()==0);
    s.marks.InfoMap.Put(&marked,{{230,0,0}});marked.SharedMarkCounterArray.clear();s.pass();
    check("expired_ai_counter_does_not_leave_cached_dot",s.added()==0);
}

void manualEnemy() {
    Scene s;s.marks.IndicatorMap.Reset();s.player.inside=false;s.otherPawn.TeamID=1;
    UPBDynamicMarkableComponent key;key.owner=&s.otherPawn;key.MiniMapTexture=&s.first.texture;key.clear=false;
    s.otherPawn.MarkableComponent=&key;s.otherPawn.at={200,100,0};
    AMarkActor_C ping;s.pawn.Mark=&ping;
    auto& source=ping.MarkResult.MarkOwner_3_DD6BB39548A6E38B8E9D27BD82A51719;
    auto& target=ping.MarkResult.MarkTarget_5_1C9EF1EB484D46D6C0CF7BA74F365E89;
    source=&s.pawn;target=&s.otherPawn;s.pass();
    check("stock_manual_enemy_ping_without_any_vision_or_sensor_rows",s.only() && s.only()->MiniMapIconInfo.Texture==key.MiniMapTexture);
    s.otherPawn.at.X=390;s.pass();check("manual_radar_tracks_target_while_ping_lives",s.only() && s.only()->MiniMapIconInfo.WorldLocation.X==390);
    s.otherPawn.at={1400,0,0};s.pass();check("manual_enemy_ping_beyond_range_shows_edge_bearing",
        s.only() && s.only()->MiniMapIconInfo.WorldLocation.X==1400 && std::abs(s.only()->MiniMapIconInfo.position.X-0.96f)<0.001f);
    s.otherPawn.at={390,100,0};
    source=&s.otherPawn;s.pass();check("manual_ping_from_wrong_life_ignored",s.added()==0);source=&s.pawn;
    AActor wall;target=&wall;s.pass();check("manual_mark_on_wall_is_not_an_enemy",s.added()==0);
    target=nullptr;s.pass();check("manual_empty_space_is_not_an_enemy",s.added()==0);
    target=&s.pawn;s.pass();check("manual_self_mark_not_an_enemy",s.added()==0);target=&s.otherPawn;
    s.otherPawn.TeamID=0;s.pass();check("manual_mark_on_teammate_is_not_an_enemy",s.added()==0);s.otherPawn.TeamID=1;
    s.otherPawn.alive=false;s.pass();check("dead_manually_marked_enemy_removed",s.added()==0);s.otherPawn.alive=true;
    APBPlayerState me;s.player.PlayerState=&me;key.bMarkedBySensor=true;key.SensorMarkCounterArray.push_back(&me);
    s.marks.SensorMarkedArray.push_back(&key);s.pass();check("same_enemy_manual_plus_pod_is_one_node",s.added()==1);
    key.bMarkedBySensor=false;s.pass();check("manual_ping_survives_pod_timeout",s.added()==1);
    ping.valid=false;s.pass();check("expired_manual_ping_retracts",s.added()==0);
}

// 零售 SupplyPoint_BP 的 PBMarkable 是静态组件：原版开启 bLocalMarked，
// 使用 InteractiveObj 和独立的 AmmoCase 纹理，无须先侦察或对准补给点。
void supplyMarkers() {
    Scene s; s.marks.IndicatorMap.Reset();
    APBSupplyPoint box; UTexture2D ammo; UPBMarkableComponent key;
    key.owner=&box; key.bLocalMarked=true; key.MarkableType=EPBMarkableType::InteractiveObj;
    key.MiniMapTexture=&ammo; key.at={200,0,0};
    s.marks.LocalMarkedArray.push_back(&key); s.player.inside=false; key.clear=false;
    s.pass();
    auto* dot=s.only();
    check("static_supply_without_enemy_or_head_uses_original_ammo_brush",dot && dot->MiniMapIconInfo.Texture==&ammo &&
          dot->MiniMapIconInfo.MarkableType==EPBMarkableType::InteractiveObj && dot->MiniMapIconInfo.Camp==EPBCamp::Neutral &&
          dot->MiniMapIconInfo.position.X==0.6f);
    Node stock;stock.parent=&s.panel;stock.owner=&s.player;stock.MiniMapIconInfo.Texture=&ammo;
    stock.MiniMapIconInfo.MarkableType=EPBMarkableType::InteractiveObj;stock.MiniMapIconInfo.WorldLocation=key.at;
    stock.MiniMapIconInfo.bMarked=false;stock.MiniMapIconInfo.position={0.59f,0.5f};
    s.hud.DrewMap.push_back(&stock);s.pass();
    check("visible_native_supply_takes_over_even_between_projection_frames",s.added()==0 && stock.parent==&s.panel);
    s.hud.NotUsedWidgetArray.push_back(&stock);s.pass();check("pooled_native_supply_does_not_hide_ammo_icon",s.added()==1);
    s.hud.NotUsedWidgetArray.clear();s.hud.DrewMap.clear();
    key.at={0,0,1001};s.pass();check("supply_outside_current_radar_range_retracts",s.added()==0);
    key.at={200,0,0};s.hud.IconPositionUVClamp_U={0,0.55f};s.pass();
    check("supply_outside_native_projection_clamp_remains_absent",s.added()==0);
    s.hud.IconPositionUVClamp_U={0,1};s.pass();check("supply_reappears_on_reentering_hud_range",s.added()==1);
    key.bLocalMarked=false;s.pass();check("private_or_disabled_static_marker_hidden",s.added()==0);
    key.bLocalMarked=true;key.owner=&s.otherPawn;s.pass();check("unrelated_interactive_object_excluded",s.added()==0);
    key.owner=&box;box.bHidden=true;s.pass();check("hidden_supply_actor_excluded",s.added()==0);
    box.bHidden=false;APBGameState previous;box.worldState=&previous;s.pass();check("supply_from_old_world_excluded",s.added()==0);
    box.worldState=nullptr;key.MiniMapTexture=nullptr;s.pass();check("missing_native_ammo_texture_does_not_make_placeholder",s.added()==0);
    key.MiniMapTexture=&ammo;s.pass();check("valid_public_supply_restored",s.added()==1);
    s.marks.LocalMarkedArray.clear();s.pass();check("unregistered_supply_retracted",s.added()==0);
    UPBIndicator head;head.owner=&s.otherPlayer;head.viewport=true;head.RelatedMarkable=&key;head.Camp=EPBCamp::Neutral;
    s.marks.IndicatorMap.Put(&key,&head);s.pass();check("foreign_supply_hud_ignored",s.added()==0);
    head.owner=&s.player;s.pass();check("local_visible_supply_indicator_without_registry_row",s.added()==1);
    s.marks.LocalMarkedArray.push_back(&key);s.pass();check("same_supply_in_hud_and_registry_drawn_once",s.added()==1);
    s.marks.LocalMarkedArray.clear();head.opacity=0;s.pass();check("no_public_source_left_retracts_supply",s.added()==0);
}

void supplyLifecycle(bool enabled) {
    Scene s;s.marks.IndicatorMap.Reset();APBSupplyPoint box;UPBMarkableComponent key;
    key.owner=&box;key.MiniMapTexture=&s.first.texture;key.bLocalMarked=true;key.MarkableType=EPBMarkableType::InteractiveObj;
    key.at={100,0,0};s.marks.LocalMarkedArray.push_back(&key);
    auto tick=[&](){std::this_thread::sleep_for(std::chrono::milliseconds(135));s.event(&s.pawn,"Actor.ReceiveTick");};
    tick();check(enabled?"live_pve_supply_visible":"supply_absent_without_local_pve_flag",s.added()==(enabled?1:0));
    if(enabled) {
        s.pawn.radar=false;tick();check("loss_of_native_radar_signal_retracts_supply",s.added()==0);
        s.pawn.radar=true;tick();check("native_radar_signal_restores_one_supply",s.added()==1);
        s.event(&s.pawn,"NotifyBeKilled");check("death_retracts_supply_immediately",s.added()==0);
        s.pawn.alive=false;s.pawn.killed=true;tick();s.pawn.alive=true;s.pawn.killed=false;tick();
        check("respawn_reattaches_one_supply",s.added()==1);
        s.mode.name="BP_PBGameMode_PvP_C";tick();check("supply_absent_after_leaving_supported_pve",s.added()==0);
    }
    s.event(&s.pawn,"ReceiveEndPlay");
}
void visibleTeammatePing() {
    Scene s; s.marks.IndicatorMap.Reset(); s.otherPawn.TeamID=1; s.otherPawn.at={200,0,0};
    APBCharacter ally; UPBDynamicMarkableComponent key; key.owner=&s.otherPawn;
    key.MiniMapTexture=&s.first.texture; s.otherPawn.MarkableComponent=&key;
    AMarkActor_C ping; UMarkWidget_C widget; UWidget glyph;
    widget.owner=&s.player; widget.viewport=true; widget.TargetImage=&glyph; widget.MarkActor=&s.otherPawn; ping.MarkWidget=&widget;
    UGameplayStatics::pings.push_back(&ping);
    ping.MarkResult.MarkOwner_3_DD6BB39548A6E38B8E9D27BD82A51719=&ally;
    ping.MarkResult.MarkTarget_5_1C9EF1EB484D46D6C0CF7BA74F365E89=&s.otherPawn;
    s.pass(); check("teammate_world_ping_without_manager_record",s.added()==1);
    glyph.visible=false;s.pass();check("hidden_teammate_world_ping_retracted",s.added()==0);
    glyph.visible=true;ally.TeamID=1;s.pass();check("opposing_pings_are_not_shared",s.added()==0);
    ally.TeamID=0;ping.MarkWidget=nullptr;s.pass();check("stale_ping_widget_link_rejected",s.added()==0);
    ping.MarkWidget=&widget;widget.MarkActor=&ally;s.pass();check("widget_showing_another_actor_rejected",s.added()==0);
    UGameplayStatics::pings.clear();
}
void replicatedTeamPing() {
    Scene s; s.marks.IndicatorMap.Reset();
    APBCharacter_BP_C ally; AMarkActor_C ping, replacement;
    UPBDynamicMarkableComponent key; key.owner=&s.otherPawn; key.MiniMapTexture=&s.first.texture;
    s.otherPawn.TeamID=1; s.otherPawn.MarkableComponent=&key; ally.Mark=&ping;
    ping.MarkResult.MarkOwner_3_DD6BB39548A6E38B8E9D27BD82A51719=&ally;
    ping.MarkResult.MarkTarget_5_1C9EF1EB484D46D6C0CF7BA74F365E89=&s.otherPawn;
    UGameplayStatics::pings.push_back(&ping);
    s.otherPawn.at={6000,0,0};s.pass();check("replicated_team_ping_beyond_range_shows_edge_bearing",
        s.only() && std::abs(s.only()->MiniMapIconInfo.position.X-0.96f)<0.001f);
    s.otherPawn.at={200,0,0};s.pass();const auto* node=s.only();
    check("same_replicated_team_target_enters_range_before_world_widget",node && s.added()==1 &&
        node->MiniMapIconInfo.Texture==key.MiniMapTexture && node->MiniMapIconInfo.WorldLocation.X==200);
    UMarkWidget_C widget;UWidget glyph; widget.owner=&s.player;widget.viewport=true;
    widget.TargetImage=&glyph;widget.MarkActor=&s.otherPawn;ping.MarkWidget=&widget;
    s.pass();check("late_world_widget_keeps_single_replicated_dot",node && s.only()==node && s.added()==1);
    ally.Mark=&replacement;s.pass();check("replaced_team_ping_cannot_survive_via_old_widget",s.added()==0);
    ally.Mark=&ping;ally.TeamID=1;s.pass();check("enemy_sender_cannot_publish_team_ping",s.added()==0);
    ally.TeamID=0;ping.MarkWidget=nullptr;s.pass();check("valid_replicated_team_ping_without_widget_returns",s.added()==1);
    ping.valid=false;s.pass();check("destroyed_team_ping_retracts_same_living_target",s.added()==0 && s.otherPawn.alive);
    UGameplayStatics::pings.clear();
}
void liveContacts() {
    Scene s; s.marks.IndicatorMap.Reset();
    APBPlayerState teamState;
    teamState.PawnPrivate=&s.otherPawn;
    teamState.bIsABot=true;
    s.state.PlayerArray.push_back(&teamState);
    UPBDynamicMarkableComponent key;
    key.owner=&s.otherPawn;key.MiniMapTexture=&s.first.texture;
    s.otherPawn.MarkableComponent=&key;
    s.otherPawn.at={200,0,0};
    s.pass();auto* dot=s.only();
    check("friendly_bot_gains_original_friendly_radar_node_without_mark",dot &&
        dot->MiniMapIconInfo.Camp==EPBCamp::Friend && dot->MiniMapIconInfo.WorldLocation.X==200);
    Node stock;stock.parent=&s.panel;stock.owner=&s.player;
    if(dot)stock.MiniMapIconInfo=dot->MiniMapIconInfo;
    s.hud.DrewMap.push_back(&stock);s.pass();
    check("native_friendly_node_suppresses_duplicate",s.added()==0);
    s.hud.DrewMap.clear();s.state.PlayerArray.clear();s.marks.DynamicMarkableArray.push_back(&key);
    s.pass();check("friend_before_pawn_private_replication",s.added()==1);
    s.otherPawn.alive=false;s.pass();check("dead_friend_retracts",s.added()==0);s.otherPawn.alive=true;
    s.otherPawn.TeamID=1;s.otherPawn.at={3200,0,0};s.pass();
    check("unmarked_enemy_registry_position_not_drawn",s.added()==0);
    UPBDynamicMarkableComponent previous;previous.owner=&s.otherPawn;previous.MiniMapTexture=key.MiniMapTexture;
    previous.bMarkedBySensor=true;previous.SensorMarkCounterArray.push_back(&teamState);
    s.marks.DynamicMarkableArray.push_back(&previous);s.pass();
    check("counter_on_previous_component_cannot_reveal_enemy",s.added()==0);
    key.bMarkedBySensor=true;key.SensorMarkCounterArray.push_back(&teamState);
    s.pass();dot=s.only();check("friendly_sensor_far_contact_keeps_bearing_without_capture_entry",
        dot && dot->MiniMapIconInfo.WorldLocation.X==3200 && std::abs(dot->MiniMapIconInfo.position.X-0.96f)<0.001f);
    s.hud.IconPositionUVClamp_V={0.125f,0.75f};s.otherPawn.at={2000,3200,0};
    s.pass();dot=s.only();check("far_diagonal_keeps_bearing_with_asymmetric_retail_canvas",
        dot && dot->MiniMapIconInfo.position.Y>0.73f && dot->MiniMapIconInfo.position.Y<=0.75f &&
        std::abs((dot->MiniMapIconInfo.position.X-0.5f)/(dot->MiniMapIconInfo.position.Y-0.5f)-0.625f)<0.001f);
    teamState.team=1;s.pass();check("enemy_team_source_retracts_contact",s.added()==0);
}
void additionalModeScope() {
    Scene s; s.mode.name="PBGameMode_Capture_BP_C";
    UWorld origin, play, another;
    UWorld::current=&play;
    UPBLocalPlayer local;
    s.player.Player=&local;
    UNetConnection conn{&s.player};UNetDriver driver{&conn};
    play.GameState=&s.state; play.NetDriver=&driver;
    origin.OwningGameInstance=play.OwningGameInstance=another.OwningGameInstance=&local;
    check("shared_rule_class_needs_local_travel",!Radar::InScope(&s.pawn));
    Radar::NoteLocalTravel(&origin,&local,"192.0.2.1:12345");
    check("remote_shared_rule_class_not_in_scope",!Radar::InScope(&s.pawn));
    Radar::NoteLocalTravel(&origin,&local,"127.0.0.1:12345");
    check("local_named_bot_mode_enters_scope",Radar::InScope(&s.pawn));
    another.GameState=&s.state;another.NetDriver=&driver;UWorld::current=&another;
    check("another_world_does_not_inherit_named_room_scope",!Radar::InScope(&s.pawn));
    UWorld::current=nullptr;
}
void missingSignalScope(bool enabled) {
    Scene s;
    UPBLocalPlayer local;
    UWorld origin, play;
    UNetConnection conn{&s.player}, nextConnection{&s.player};
    UNetDriver driver{&conn};
    play.GameState=&s.state;play.NetDriver=&driver;UWorld::current=&play;
    origin.OwningGameInstance=play.OwningGameInstance=&local;
    s.player.Player=&local;
    UGameplayStatics::levelName="Warehouse";
    Radar::NoteLocalTravel(&origin,&local,"192.0.2.1:12345");
    check("missing_radar_never_uses_remote_room",!Radar::MissingSignalFallback(&s.pawn));
    Radar::NoteLocalTravel(&origin,&local,"127.0.0.1:12345");
    if(enabled){
        for(const auto* rule:{"BP_PBGameMode_Rush_PVE_Easy_C","BP_PBGameMode_Rush_PVE_Normal_C",
                              "BP_PBGameMode_Rush_PVE_Hard_C","PBGameMode_Rush_BP_C"}){
            s.mode.name=rule;
            check(rule,Radar::MissingSignalFallback(&s.pawn));
        }
        s.pawn.alive=false;
        check("missing_radar_does_not_restore_spectator_radar",!Radar::MissingSignalFallback(&s.pawn));
        s.pawn.alive=true;s.mode.name="PBGameMode_Training_C";
        check("missing_radar_does_not_restore_other_modes",!Radar::MissingSignalFallback(&s.pawn));
        s.mode.name="BP_PBGameMode_Rush_PVE_Normal_C";
        UGameplayStatics::levelName="DataCenter";
        check("native_map_keeps_signal_boundaries",!Radar::MissingSignalFallback(&s.pawn));
        UGameplayStatics::levelName="Warehouse";
        driver.ServerConnection=&nextConnection;
        check("replacement_connection_cannot_inherit_radar",!Radar::MissingSignalFallback(&s.pawn));
    }else check("missing_radar_needs_pve_opt_in",!Radar::MissingSignalFallback(&s.pawn));
    UWorld::current=nullptr;UGameplayStatics::levelName.clear();
}
int main(int argc,char** argv) {
    const bool enabled=argc==1;
    UKismetSystemLibrary::requested=enabled;
    if(enabled){visibleAndNative();elevations();poolAndVisibility();rejectAndRecover();cacheAndTargets();staleMapRecord();replicatedMarks();manualEnemy();visibleTeammatePing();replicatedTeamPing();supplyMarkers();liveContacts();additionalModeScope();}
    missingSignalScope(enabled);
    lifecycle(enabled);
    supplyLifecycle(enabled);
    std::printf("SUMMARY passed=%d failed=%d\n",passed,failed);
#ifdef RADAR_BASELINE
    return 0;
#else
    return failed?1:0;
#endif
}
