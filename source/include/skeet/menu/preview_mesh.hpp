#pragma once
#include "skeet/render_queue.hpp"
#include <filesystem>
#include <vector>
#include <string>
namespace skeet::ui {
struct PreviewVertex {float x,y,z;};
struct PreviewFace {std::uint32_t a,b,c,material;};
struct PreviewMesh {std::vector<PreviewVertex> vertices;std::vector<PreviewFace> faces;float bottom=0,height=1;};
bool load_preview_mesh(const std::filesystem::path&,PreviewMesh&,std::u16string& error);
const PreviewMesh* character_preview_mesh(bool phoenix);
void draw_preview_mesh(RenderQueue&,const PreviewMesh&,Point feet,float height,float yaw,std::uint32_t color,std::uint32_t material,bool tinted);
}
