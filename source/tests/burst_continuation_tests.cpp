#include "skeet/rage/burst_continuation.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include "skeet/network/instant_budget.hpp"
#include "skeet/network/packet_control.hpp"
using namespace skeet;
static void check(bool b,const char* s){if(!b){std::fprintf(stderr,"FAIL: %s\n",s);std::exit(1);}}
int main(){
 using namespace network;
 check(instant_requested_budget(16,true)==16&&instant_requested_budget(16,false)==16,"Instant cannot silently expand the configured packet budget");
 check(exploit_charge_limit(16,1,true)==14&&exploit_charge_limit(18,1,true)==15&&exploit_charge_limit(62,10,true)==15,"Instant retains established native charge ceiling");
 check(exploit_charge_limit(16,1,false)==14&&exploit_charge_limit(62,1,false)==15,"legacy charge policy unchanged");
 check(exploit_charge_limit(7,1,true)==5&&exploit_charge_limit(3,1,true)==1,"restricted budgets never create extra charge");
 check(instant_firing_span(17,true)==16&&instant_firing_span(15,true)==15&&instant_firing_span(17,false)==17,"reserve is not serialized and history restriction survives");
 check(network_command_budget(true,false,false,0,instant_requested_budget(16,true))==16,"configured-budget path no longer silently requests nineteen");
 check(network_command_budget(false,false,false,0,18)==7&&network_command_budget(true,true,true,1,18)==3,"existing rule restrictions retain precedence");
 alignas(8) std::array<std::byte,64> player{},weapon{},rules{};
 auto set=[](auto& storage,unsigned offset,auto value){std::memcpy(storage.data()+offset,&value,sizeof value);};
 float now=10.f;void* game_rules=rules.data();
 weapon::FireStateBindings b{&game_rules,&now,{0,4,8,12,16,20,24,28,32,36,40,44,48,52,56}};
 set(weapon,0,std::uint16_t(38));set(weapon,28,10);set(player,20,2);
 set(player,32,9.f);set(weapon,36,10.05f);set(weapon,52,12.f);
 client::Command input{};weapon::FireReadinessDiagnostic trace;
 auto diagnose=[&](const char* reason){
  auto native=weapon::evaluate_fire_state(b,player.data(),weapon.data(),input);
  auto detailed=weapon::evaluate_fire_state_diagnostic(b,player.data(),weapon.data(),input,trace);
  check(native.primary_ready==detailed.primary_ready&&native.secondary_ready==detailed.secondary_ready&&native.burst_ready==detailed.burst_ready,"diagnostics preserve native firing results");
  check(std::string_view(trace.reason)==reason,"specific primary-fire rejection reason");
 };
 diagnose("weapon_cooldown");check(trace.time==10.f&&trace.next_primary==10.05f&&trace.ammunition==10,"raw readiness clocks and ammo captured");
 set(player,32,11.f);diagnose("player_cooldown");set(player,32,9.f);
 set(weapon,28,0);diagnose("empty_clip");set(weapon,28,10);
 set(player,16,std::uint8_t(1));diagnose("player_block");set(player,16,std::uint8_t(0));
 set(rules,56,std::uint8_t(1));diagnose("game_rules");set(rules,56,std::uint8_t(0));
 set(player,20,3);set(player,24,std::uint8_t(1));diagnose("team_player_state");set(player,20,2);
 now=11.f;diagnose("ready");
 rage::BurstContinuation p; client::CommandFrame f{};client::Command c{};
 f.weapon_address=99;p.parent=100;p.weapon=99;p.armed=true;
 int evaluations=0;
 p.evaluate=[&](auto& frame,auto& command){++evaluations;command.angles={1,2,0};return evaluations>1;};
 c.movement.buttons=1;
 check(!p.prepare(101,f,c,true)&&c.movement.buttons==1,"other parent cannot change commands");
 f.weapon_address=98;check(!p.prepare(100,f,c,true),"weapon swap rejected");f.weapon_address=99;
 check(p.prepare(100,f,c,false)&&!(c.movement.buttons&1)&&evaluations==0,"cooldown avoids evaluation and firing");
 check(p.tested==1&&p.cooldown_ticks==1&&p.ready_tick==-1,"cooldown diagnostics do not invent readiness");
 f.tick_base_c8=201;
 check(p.prepare(100,f,c,true)&&!(c.movement.buttons&1)&&!p.consumed,"failed hit chance permits later valid tick");
 check(p.ready_tick==201&&p.rejected==1&&p.selected_tick==-1,"first readiness retained on rejection");
 f.tick_base_c8=202;c.number=102;
 check(p.prepare(100,f,c,true)&&(c.movement.buttons&1)&&p.consumed,"first valid tick schedules second shot");
 check(p.ready_tick==201&&p.selected_tick==202&&p.selected_command==102,"selected command and simulation tick recorded separately");
 int reports=0;p.report=[&](const auto& trace,const char*){++reports;check(trace.tested==3,"summary retains counters");};
 p.finish("fixture");check(reports==1,"explicit summary emission");
 check(p.prepare(100,f,c,true)&&!(c.movement.buttons&1)&&evaluations==2,"no third firing command");
 auto owner=std::make_shared<int>(7);std::weak_ptr<int> weak=owner;
 p.lifetime=owner;owner.reset();check(!weak.expired(),"binding owner retained after firing returns");
 p.reset();check(!p.armed&&!p.evaluate&&!p.publish&&weak.expired(),"reset releases retained plan and binding owner");
 p.parent=100;p.weapon=99;p.armed=true;
 auto held=std::make_shared<int>(42);std::weak_ptr<int> retained=held;
 p.lifetime=held;held.reset();
 p.evaluate=[&](auto&,auto&){p.reset();check(!retained.expired(),"active evaluation keeps binding owner alive across reset");return true;};
 p.prepare(100,f,c,true);check(!(c.movement.buttons&1)&&!p.consumed&&retained.expired(),"reset invalidates evaluation result and releases owner after callback");
 p.parent=100;p.weapon=99;p.armed=true;int calls=0;
 p.evaluate=[&](auto&,auto&){++calls;p.prepare(100,f,c,true);return true;};
 p.prepare(100,f,c,true);check(calls==1,"recursive evaluation is bounded");
 p.reset();p.armed=true;calls=0;
 p.publish=[&](auto& frame){++calls;p.publish_frame(frame);p.reset();};
 p.publish_frame(f);check(calls==1&&!p.armed,"publishing tolerates reset and prevents recursive invocation");
 p.armed=true;p.parent=100;p.weapon=99;
 p.evaluate=[](auto&,auto&)->bool{throw 7;};
 try {p.prepare(100,f,c,true);}catch(int){}
 check(!p.evaluating,"evaluation guard clears on exception");p.reset();
 p.armed=true;p.parent=100;p.weapon=99;calls=0;
 p.evaluate=[&](auto&,auto&){++calls;return false;};
 for(int i=0;i<16;++i)p.prepare(100,f,c,true);
 check(calls==2&&p.evaluation_calls==2&&p.evaluation_deferred==14&&!(c.movement.buttons&1),"failed followup work bounded without bypassing validation");
 p.reset();p.armed=true;p.parent=100;p.weapon=99;calls=0;
 p.evaluation_us=2000;p.evaluate=[&](auto&,auto&){++calls;return true;};
 p.prepare(100,f,c,true);
 check(calls==0&&p.evaluation_deferred==1&&!(c.movement.buttons&1),"spent evaluation budget defers retries without a blind shot");p.reset();
 std::puts("PASS: burst identity, cooldown, retry, earliest acceptance, two-shot bound and cleanup");
}
