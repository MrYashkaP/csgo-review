#include "skeet/rage_hitchance.hpp"
#include "skeet/resolver_runtime/next_attempt.hpp"
#include "../src/rage_safe_point_detail.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>
using namespace skeet;
static void check(bool ok,const char* why){if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
struct ClipState {const void* hit;int calls=0;};
static int clip(void* c,const RageRay&,const RageScanHitbox& box,RageTrace& trace){
 auto& s=*static_cast<ClipState*>(c);++s.calls;
 if(box.engine_hitbox!=s.hit)return -1;
 trace.fraction=.5f;return 0;
}
static resolver_runtime::AttemptTarget* lookup(void* c,std::uint32_t){return static_cast<resolver_runtime::AttemptTarget*>(c);}
int main(){
 std::array<RageScanHitbox,8> boxes{};
 for(auto& b:boxes)b.hitgroup=5;
 boxes[7].engine_hitbox=&boxes[7];
 ClipState cs{&boxes[7]};
 RageHitchanceInput input{{0,0,0},{{1,0,0},{0,1,0},{0,0,1}},100,boxes,1,5,0};
 std::array<RageSpreadSample,32> samples{};
 const auto chance=evaluate_rage_hitchance(input,samples,{&cs,clip});
 check(chance.hits==32 && chance.fraction==1,"short models still test valid hitbox 7 after absent indices 15..18");
 using namespace resolver_runtime;
 auto record=std::make_unique<lagcomp::LagRecord>();
 record->header.resolver_index=1;record->header.resolver_mode=0;record->header.flags=0x80;
 float adjustment=0;AttemptTarget target{};target.animation_adjustment=&adjustment;
 target.studio_model=&target;target.hitbox_set=true;target.hitbox_count=1;
 target.hitboxes[0]=&target;target.hitboxes[1]=&boxes;
 ClipState bounded{&boxes};AttemptEngine engine{&target,lookup,nullptr,{&bounded,clip}};
 const RageVector origin{0,0,0},direction{1,0,0};
 AttemptShot shot{*record,0,0,1,100};
 check(choose_next_attempt({},shot,1,true,&origin,&direction,engine)==1 && bounded.calls==1,"miss geometry respects declared hitbox count");
 bounded.hit=&target;bounded.calls=0;
 check(choose_next_attempt({},shot,1,true,&origin,&direction,engine)==2,"valid intersecting hypothesis still advances attempt");
 AttemptShot confirmed{*record,0,1,1,100};bounded.calls=0;
 check(choose_next_attempt({},confirmed,1,true,&origin,&direction,engine)==0 && bounded.calls==0,"confirmed shot does not trigger miss elimination");
 std::array<Matrix3x4,3> matrices{};
 for(auto& m:matrices)for(unsigned i=0;i<3;++i)m.rows[i][i]=1;
 RageLocalHitbox local{};local.hitgroup=3;local.radius=2;local.minimum={10,0,-2};local.maximum={10,0,2};
 auto one=rage_point_detail::build_safe_point_bounds({0,0,0},{10,0,0},local,{matrices.data(),1});
 auto two=rage_point_detail::build_safe_point_bounds({0,0,0},{10,0,0},local,{matrices.data(),2});
 auto three=rage_point_detail::build_safe_point_bounds({0,0,0},{10,0,0},local,matrices);
 check(!one.points.empty() && one.points.size()==three.points.size(),"single-candidate safepoints retained");
 check(!two.points.empty(),"two-candidate safepoints retained");
 for(auto* bounds:{&one,&two,&three})for(const auto& capsule:bounds->last_hypotheses)
  check(capsule.radius==2 && capsule.first[0]==10,"all downstream capsule slots initialized from real hypotheses");
 std::puts("PASS: unsorted hitboxes, bounded miss geometry, confirmed-shot preservation, one/two/three candidate safepoints");
}
