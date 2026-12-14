#include "skeet/resolver_v2/core.hpp"
#include "skeet/resolver_runtime/layer_evidence.hpp"
#include "skeet/network/burst_feasibility.hpp"
#include "skeet/network/burst_delivery.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace skeet;
static void check(bool b,const char* message){if(!b){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
static void outcomes_and_quality(){
 using namespace resolver_v2;Model m;const std::array<float,3> poses{-60,0,60};
 m.align_candidates(0,poses,10);
 for(int c=1;c<=12;++c)m.observe_geometry_at(0,1,c,10,10,poses);
 check(m.select(0,0,10).informed,"fixture has unique matched evidence");
 for(int c=13;c<=15;++c)m.trial_geometry_at(0,0,c,10.1f,10.1f,poses);
 check(m.select(0,0,10.3f).informed,"pending fire does not prematurely age old support");
 check(!m.select(0,0,10.4f).informed,"mature unanswered events release stale support");
 m.resolve_shot(13,Outcome::death);m.resolve_shot(14,Outcome::origin_mismatch);m.resolve_shot(15,Outcome::obstructed);
 check(m.select(0,0,10.4f).informed,"non-pose outcomes remove unanswered streak");
 check(m.note_prediction(0,poses,0,99,10.4f),"record support before outcome with exact geometry");
 check(!m.note_prediction(0,poses,0,99,10.4f),"prediction command deduplicated");
 m.resolve_shot(99,Outcome::unconfirmed);m.resolve_shot(99,Outcome::confirmed);
 check(!m.resolve_shot(99,Outcome::death),"late cancellation cannot replace confirmed outcome");
 auto d=m.diagnostics();std::uint64_t issued=0,hit=0,unknown=0;
 for(const auto& b:d.support_buckets){issued+=b.issued;hit+=b.confirmed;unknown+=b.unconfirmed;}
 check(issued==1&&hit==1&&unknown==0,"support buckets correct late confirmation without double counting");
 const std::array<float,3> wrong{0,-60,60};check(!m.note_prediction(0,wrong,0,100,10.4f),"changed geometry cannot inherit an old score");
 m.reset_history();check(!m.resolve_shot(99,Outcome::unconfirmed),"history reset preserves reconciled identity");
 m.reset();check(m.resolve_shot(99,Outcome::death),"full lifecycle reset clears old outcome");
}
static void spread_is_not_pose_failure(){
 using namespace resolver_v2;const std::array<float,3> poses{-60,0,60};
 const auto fixture=[&](Model& m){
  m.align_candidates(0,poses,10);
  for(int c=1;c<=12;++c)m.observe_geometry_at(0,1,c,10,10,poses);
  for(int c=13;c<=15;++c)m.trial_geometry_at(0,0,c,10.1f,10.1f,poses);
 };
 Model spread;fixture(spread);
 check(!spread.select(0,0,10.4f).informed,"three unanswered fires mark the pose stale");
 for(int c=13;c<=15;++c)check(spread.resolve_shot(c,Outcome::spread),"spread outcome accepted");
 check(spread.select(0,0,10.4f).informed&&spread.select(0,0,10.4f).candidate==0,"spread misses do not count against the aimed pose");
 check(spread.diagnostics().outcomes[unsigned(Outcome::spread)]==3,"spread outcomes counted separately");
 Model resolver;fixture(resolver);
 for(int c=13;c<=15;++c)resolver.resolve_shot(c,Outcome::unconfirmed);
 check(!resolver.select(0,0,10.4f).informed,"resolver misses still count against the aimed pose");
 Model late;fixture(late);late.resolve_shot(13,Outcome::spread);
 check(late.resolve_shot(13,Outcome::confirmed),"late matched hurt supersedes spread");
 check(!late.resolve_shot(13,Outcome::unconfirmed),"spread cannot be downgraded to a pose failure");
}
static void memory_across_lives(){
 using namespace resolver_v2;const std::array<float,3> poses{-60,0,60};
 const auto hits=[&](Model& m,float t){m.align_candidates(0,poses,t);for(int c=1;c<=12;++c)m.observe_geometry_at(0,1,c,t,t,poses);};
 Model kept;kept.set_policy(cross_life_policy);check(kept.bind_identity(1),"first entity binds");hits(kept,10);
 check(kept.select(0,0,40).informed,"cross-life policy keeps support for half a minute");
 check(!kept.bind_identity(1),"same entity keeps its evidence");
 check(kept.select(0,0,40).informed,"rebinding the same entity changes nothing");
 Model legacy;hits(legacy,10);
 check(!legacy.select(0,0,40).informed,"default policy still forgets after its retention");
 check(kept.bind_identity(2),"different entity binds");
 check(!kept.select(0,0,40).informed,"a different entity in the slot starts fresh");
 check(!kept.observe_geometry_at(0,1,5,41,41,poses),"old commands stay deduplicated after rebinding");
 Model clock;clock.set_policy(cross_life_policy);hits(clock,500);
 check(clock.align_candidates(0,poses,3),"a clock that runs backwards rebases instead of rejecting");
 check(!clock.select(0,0,3).informed,"evidence from the previous timeline is dropped");
 Model shifted;shifted.set_policy(cross_life_policy);hits(shifted,500);
 check(!shifted.align_candidates(0,poses,499.8f),"a quarter-second tick-base shift is not a new timeline");
 check(shifted.select(0,0,500).informed,"evidence survives a tick-base shift");
}
static void related_prior(){
 using namespace resolver_v2;Model m;const std::array<float,7> poses{-58,0,58,-20,20,-35,35};
 m.align_candidates(0,poses,10);m.align_candidates(2,poses,10);m.align_candidates(3,poses,10);
 for(int c=1;c<=12;++c)m.observe_geometry_at(0,16,c,10,10,poses);
 const auto p=m.select(2,0,10,7);
 check(p.candidate==4&&p.basis==Basis::related&&!p.informed&&p.effective_hits==0,"related motion supplies only a geometry-matched scheduling prior");
 check(m.consensus_mask(2,10,7)==127,"transferred preference never narrows pose consensus");
 check(m.select(3,0,10,7).candidate==0,"grounded prior does not cross into airborne context");
 m.trial_geometry_at(2,0,80,10,10,poses);check(m.select(2,0,10,7).basis!=Basis::related,"local exploration supersedes transferred prior");
}
static void robust_layers(){
 std::array<resolver_runtime::LayerResidualProfile,3> profiles{};std::array<float,3> score{};
 for(unsigned i=0;i<3;++i){profiles[i].valid=15;profiles[i].errors.fill(0);for(unsigned c=1;c<4;++c)profiles[i].errors[c]=float(i)*.1f;}
 profiles[0].errors[0]=1e6f;
 check(resolver_runtime::discriminative_layer_scores(profiles,score)&&score[0]<score[1],"one outlier channel cannot overwhelm three agreeing channels");
}
static void dt(){
 using namespace network;const float interval=1.f/64;
 auto p=burst_feasibility(100+interval,100+.25f,99,interval,10,14);
 check(p.required==16&&!p.fits,"quarter-second weapon does not fit fourteen generated ticks");
 p=burst_feasibility(100+interval,100+.25f,99,interval,10,16);check(p.fits&&p.required==16,"same forecast fits only an existing sixteen-command span");
 check(!burst_feasibility(100,100,100,interval,0,16).fits,"empty weapon never forecast as viable");
 check(!burst_feasibility(100,100,100,0,10,16).fits,"invalid clocks rejected");
 BurstDeliveryLedger ledger;check(ledger.record(100,116),"pair retained");
 ledger.packet(101,116,true,true);check(!ledger.find(100)->range_encoded,"packet containing only second command is not a pair");
 ledger.packet(100,116,false,false);check(ledger.find(100)->range_declared&&!ledger.find(100)->range_encoded,"declared range distinguished from verified writer path");
 ledger.packet(100,116,true,false);check(ledger.find(100)->range_encoded&&!ledger.find(100)->local_send_accepted,"encoding is not successful local send");
 ledger.packet(100,116,true,true);
 auto second=ledger.feedback(116,false);check(second&&second->second_fire&&!second->first_fire,"second confirmation cannot invent first fire");
 check(!ledger.feedback(116,false),"duplicate event ignored");
 auto first=ledger.feedback(100,false);check(first&&first->first_fire&&first->second_fire&&!first->first_hurt,"two firing events are not two hits");
 ledger.feedback(100,true);check(ledger.find(100)->first_hurt&&!ledger.find(100)->second_hurt,"hits tracked independently");
 ledger.reset();check(!ledger.find(100),"map reset clears packet correlation");
 check(ledger.record(0xfffffffeu,1u),"bounded unsigned command wrap supported");ledger.packet(0xfffffffeu,1u,true,true);check(ledger.find(0xfffffffeu)->range_encoded,"wrapped packet range contains both commands");
}
int main(){outcomes_and_quality();spread_is_not_pose_failure();memory_across_lives();related_prior();robust_layers();dt();std::puts("PASS: typed outcomes, spread misses excluded from pose failure, cross-life memory and clock rebase, pending grace, immutable quality buckets, related priors, bounded layer signals, weapon feasibility and delivery correlation");}
