#include "skeet/effects/model_render.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
using namespace skeet;
using namespace skeet::effects;
static void check(bool value,const char* name) { if(!value) {std::fprintf(stderr,"FAIL: %s\n",name);std::exit(1);} }
static float sine(float x) {return std::sin(x);}
static float cosine(float x) {return std::cos(x);}
int main() {
    std::array<Matrix3x4,1> bones{};
    for(unsigned i=0;i<3;++i) bones[0].rows[i][i]=1;
    bones[0].rows[0][3]=2;
    const auto original=bones;
    FakeModelPose pose{};
    pose.available=true;pose.capture_tick=100;pose.current_tick=105;
    pose.observed_yaw=30;pose.reference_yaw=0;pose.bones=bones;
    const RageVector origin{100,200,300};
    const RageTrigonometry trig{sine,cosine};
    std::array<Matrix3x4,2> output{};
    output[1].rows[0][0]=12345;
    check(build_fake_model_matrices(pose,origin,output,trig),"valid local snapshot draws");
    check(output[0].rows[0][3]==102 && output[0].rows[1][3]==200 && output[0].rows[2][3]==300,"relative snapshot translated to render origin");
    check(output[1].rows[0][0]==12345,"only captured bone count written");
    check(std::memcmp(bones.data(),original.data(),sizeof(bones))==0,"source snapshot remains unchanged");
    check(!build_fake_model_matrices(pose,origin,std::span<Matrix3x4>{},trig),"insufficient output rejected");
    pose.current_tick=117;
    check(!build_fake_model_matrices(pose,origin,output,trig),"stale snapshot rejected");
    pose.current_tick=83;
    check(!build_fake_model_matrices(pose,origin,output,trig),"far future snapshot rejected");
    pose.current_tick=105;pose.capture_tick=std::numeric_limits<std::int32_t>::min()+105;
    check(!build_fake_model_matrices(pose,origin,output,trig),"half-range difference rejected without overflow");
    pose.capture_tick=std::numeric_limits<std::int32_t>::max()-2;
    pose.current_tick=std::numeric_limits<std::int32_t>::min()+2;
    check(build_fake_model_matrices(pose,origin,output,trig),"nearby wrapped command numbers remain valid");
    pose.capture_tick=100;pose.current_tick=105;pose.available=false;
    check(!build_fake_model_matrices(pose,origin,output,trig),"missing snapshot not fabricated");
    pose.available=true;pose.observed_yaw=0;
    check(!build_fake_model_matrices(pose,origin,output,trig),"overlapping pose suppressed");
    pose.observed_yaw=30;
    bones[0].rows[0][0]=std::numeric_limits<float>::quiet_NaN();
    check(!build_fake_model_matrices(pose,origin,output,trig),"nonfinite bones rejected");
    bones=original;
    pose.blend=1;pose.rotation_radians=1.57079632679f;
    check(!build_fake_model_matrices(pose,origin,output,{}),"missing rotation callbacks rejected");
    check(build_fake_model_matrices(pose,origin,output,trig),"rotated local snapshot draws");
    check(std::fabs(output[0].rows[0][3]-100)<.001f && std::fabs(output[0].rows[1][3]-202)<.001f,"rotated snapshot translated consistently");
    std::puts("PASS: fake chams transforms, bounds, freshness, wraparound, unavailable/overlapping poses, finite inputs and snapshot immutability");
}
