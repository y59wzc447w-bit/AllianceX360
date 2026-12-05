#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

// Guest-side dashboard surface: deterministic 640x480 RGBA output, independent
// of Win32/GDI. The emulator's presentation layer can upload pixels as a texture.
namespace alliance::dashboard {
enum class Section : uint8_t { Games, Social, Music, Video, System };
enum class Input : uint8_t { Left, Right, Up, Down, Confirm, Back };
class GuestDashboard {
public:
 static constexpr uint32_t Width=640,Height=480;
 using Pixel=uint32_t; // 0xAARRGGBB
 bool booted() const noexcept { return booted_; }
 void boot() noexcept { booted_=true; }
 Section section() const noexcept { return section_; }
 void handle(Input input) noexcept {
  if(!booted_)return;
  switch(input){
   case Input::Left: section_=Section((uint8_t(section_)+4)%5);break;
   case Input::Right: section_=Section((uint8_t(section_)+1)%5);break;
   case Input::Up: selection_=selection_?selection_-1:0;break;
   case Input::Down: selection_=std::min(selection_+1,libraryCount_?libraryCount_-1:0);break;
   case Input::Confirm: if(section_==Section::Games)gameFocused_=true;break;
   case Input::Back: gameFocused_=false;break;
  }
 }
 void setLibraryCount(size_t count) noexcept {
  libraryCount_=count;selection_=count?std::min(selection_,count-1):0;
 }
 size_t selection()const noexcept{return selection_;}
 bool gameFocused()const noexcept{return gameFocused_;}
 // XInput-compatible mask. Actions fire only on button rising edges.
 void handleButtonState(uint16_t buttons) noexcept {
  uint16_t pressed=uint16_t(buttons&~previousButtons_);previousButtons_=buttons;
  if(pressed&0x0004)handle(Input::Left);
  if(pressed&0x0008)handle(Input::Right);
  if(pressed&0x0001)handle(Input::Up);
  if(pressed&0x0002)handle(Input::Down);
  if(pressed&0x1000)handle(Input::Confirm); // A
  if(pressed&0x2000)handle(Input::Back); // B
 }
 // Reuses host-owned pixel storage; suitable for texture upload each frame.
 void renderInto(std::vector<Pixel>& out)const {
  out.assign(size_t(Width)*Height,0xff101a22u);
  auto rect=[&](int x,int y,int w,int h,Pixel c){
   x=std::clamp(x,0,int(Width));y=std::clamp(y,0,int(Height));
   int xe=std::clamp(x+w,0,int(Width)),ye=std::clamp(y+h,0,int(Height));
   for(int py=y;py<ye;++py)std::fill(out.begin()+size_t(py)*Width+x,out.begin()+size_t(py)*Width+xe,c);
  };
  // NXE-inspired luminous horizon and floor, not copied console artwork.
  for(int y=0;y<Height;++y){uint8_t g=uint8_t(24+std::min(95,y/5));rect(0,y,Width,1,0xff000000u|(uint32_t(g/2)<<16)|(uint32_t(g)<<8)|uint32_t(g/2));}
  rect(0,116,Width,2,0xff75d62eu);
  constexpr std::array<Pixel,5> colors={0xff75d62eu,0xff267bb5u,0xff9a62cdu,0xffd77b36u,0xff4c9e9eu};
  constexpr std::array<std::string_view,5> names={"GAMES","SOCIAL","MUSIC","VIDEO","SYSTEM"};
  for(int i=0;i<5;++i){int x=36+i*116;int w=i==int(section_)?108:94;int y=i==int(section_)?154:166;
   rect(x,y,w,112,0xff17242bu);rect(x,y,w,5,colors[i]);
   rect(x+10,y+16,w-20,58,colors[i]);rect(x+10,y+84,w-20,3,0xffd8e4e8);
   if(i==int(section_)){rect(x-3,y-3,w+6,3,0xfff4fff5);rect(x-3,y+112,w+6,3,0xfff4fff5);}
  }
  rect(28,304,584,132,0xff17232au);rect(28,304,584,3,colors[size_t(section_)]);
  if(section_==Section::Games){for(size_t i=0;i<std::min<size_t>(libraryCount_,5);++i){int y=320+int(i)*21;rect(44,y,552,17,i==selection_?0xff285f35:0xff202f36);}}
  else {rect(48,328,544,42,0xff24343bu);rect(48,382,544,28,0xff202f36);}
  }
 std::vector<Pixel> render()const {std::vector<Pixel> out;renderInto(out);return out;}
private:
 bool booted_=false,gameFocused_=false;
 uint16_t previousButtons_=0;
 Section section_=Section::Games;
 size_t selection_=0,libraryCount_=0;
};
} // namespace alliance::dashboard
