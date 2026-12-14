#include "skeet/menu/preview_mesh.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <numeric>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace skeet::ui {
bool load_preview_mesh(const std::filesystem::path& path,PreviewMesh& result,std::u16string& error){
 result={};error.clear();try{
 std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f){error=u"Character asset missing";return false;}
 const auto size=f.tellg();if(size<16 || size>4*1024*1024){error=u"Invalid model size";return false;}
 f.seekg(0);std::array<std::uint32_t,4> h{};f.read(reinterpret_cast<char*>(h.data()),16);
 if(h[0]!=0x314d4c46u || h[1]!=1 || h[2]<3 || h[2]>100000 || h[3]<1 || h[3]>100000 || std::uint64_t(size)!=16ull+12ull*h[2]+16ull*h[3]){error=u"Invalid model header";return false;}
 PreviewMesh mesh;mesh.vertices.resize(h[2]);mesh.faces.resize(h[3]);f.read(reinterpret_cast<char*>(mesh.vertices.data()),std::streamsize(mesh.vertices.size()*12));f.read(reinterpret_cast<char*>(mesh.faces.data()),std::streamsize(mesh.faces.size()*16));if(!f){error=u"Incomplete model";return false;}
 float lo=1000,hi=-1000;for(const auto& v:mesh.vertices){if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z)||std::abs(v.x)>1000||std::abs(v.y)>1000||std::abs(v.z)>1000){error=u"Invalid model vertex";return false;}lo=std::min(lo,v.y);hi=std::max(hi,v.y);}
 for(const auto& t:mesh.faces)if(t.a>=h[2]||t.b>=h[2]||t.c>=h[2]){error=u"Invalid model index";return false;}
 if(hi-lo<1){error=u"Invalid model bounds";return false;}mesh.bottom=lo;mesh.height=hi-lo;result=std::move(mesh);return true;
 }catch(...){error=u"Cannot read character asset";return false;}
}
const PreviewMesh* character_preview_mesh(bool phoenix){
 struct Assets {std::array<PreviewMesh,2> mesh;Assets(){
  HMODULE module=nullptr;std::array<wchar_t,32768> path{};
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&character_preview_mesh),&module))return;
  const auto n=GetModuleFileNameW(module,path.data(),DWORD(path.size()));if(!n || n>=path.size())return;
  const auto base=std::filesystem::path(path.data()).parent_path()/L"preview-models";std::u16string error;
  load_preview_mesh(base/L"ctm_sas.mesh",mesh[0],error);load_preview_mesh(base/L"tm_phoenix.mesh",mesh[1],error);
 }};static const Assets assets;const auto& mesh=assets.mesh[phoenix?1:0];return mesh.faces.empty()?nullptr:&mesh;
}
void draw_preview_mesh(RenderQueue& q,const PreviewMesh& mesh,Point feet,float height,float yaw,std::uint32_t color,std::uint32_t material,bool tinted){
 if(mesh.vertices.empty() || mesh.faces.empty() || !std::isfinite(height) || height<=0 || !std::isfinite(yaw))return;
 const float rad=yaw*0.01745329252f,cs=std::cos(rad),sn=std::sin(rad),scale=height/mesh.height;
 struct Projected {float x,y,z;int sx,sy;};std::vector<Projected> p;p.reserve(mesh.vertices.size());
 for(const auto& v:mesh.vertices){const float x=v.x*cs+v.z*sn,z=-v.x*sn+v.z*cs;const float perspective=180.f/(180.f-z);p.push_back({x,v.y,z,feet.x+int(x*scale*perspective),feet.y-int((v.y-mesh.bottom)*scale*perspective)});}
 std::vector<std::size_t> order(mesh.faces.size());std::iota(order.begin(),order.end(),0);
 const auto depth=[&](std::size_t i){const auto& t=mesh.faces[i];return p[t.a].z+p[t.b].z+p[t.c].z;};std::sort(order.begin(),order.end(),[&](auto a,auto b){return depth(a)<depth(b);});
 for(auto index:order){const auto& t=mesh.faces[index];const auto& a=p[t.a];const auto& b=p[t.b];const auto& c=p[t.c];
  const float ux=b.x-a.x,uy=b.y-a.y,uz=b.z-a.z,vx=c.x-a.x,vy=c.y-a.y,vz=c.z-a.z;
  const float nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx,len=std::sqrt(nx*nx+ny*ny+nz*nz);if(len<0.00001f)continue;
  float light=0.32f+0.68f*std::abs((nx*0.3f+ny*0.45f+nz*0.84f)/len);if(tinted && material==1)light=1.f;
  if(tinted && material==3)light=std::clamp(light*light*1.35f,0.2f,1.f);
  std::uint32_t base=color;if(!tinted){constexpr std::array<std::uint32_t,5> palette{0xff6e6b62,0xff46413b,0xff727476,0xff53565b,0xff888b8d};base=palette[t.material%palette.size()];}
  std::uint32_t shaded=base&0xff000000u;for(unsigned shift:{0u,8u,16u})shaded|=std::uint32_t(float((base>>shift)&255)*std::clamp(light,0.f,1.f))<<shift;
  q.triangle({a.sx,a.sy,b.sx,b.sy,c.sx,c.sy,shaded});
 }
}
}
