#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <Xinput.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <commctrl.h>
#include <cwctype>
#include <cwchar>
#include <string>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <cstdint>
#include <array>
#include <bit>
#include <deque>
#include <cmath>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <unordered_map>
#include <functional>
#include <memory>
#include "xbox_export_tables.hpp"
#include "xex_crypto.hpp"
#include "xex_security.hpp"
#include "xex_loader.hpp"
#include "xex_decrypt_pipeline.hpp"
#include "xex_aes_provider.hpp"
#include "xex_image.hpp"
#include "pe_image_mapper.hpp"
#include "xex2_header.hpp"
#if defined(ALLIANCE_HAS_GAMEINPUT)
#include <v4/GameInput.h>
using AllianceGameInput = GameInput::v4::IGameInput;
using AllianceGameInputReading = GameInput::v4::IGameInputReading;
#endif
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"xinput.lib")
#pragma comment(lib,"dbghelp.lib")

// Minimal guest-address-space primitive for future XEX loading.
// It deliberately does not map guest addresses into host pointers or execute code.
namespace alliance::runtime {
struct Region { uint32_t base; std::vector<uint8_t> bytes; };
class AddressSpace {
 std::vector<Region> regions_;
 // Bounded guest pool arena. Allocations are guest virtual regions, never host pointers.
 std::unordered_map<uint32_t,size_t> heapAllocations_;
 size_t heapBytes_=0;
 static constexpr uint32_t HeapBegin=0x70000000u,HeapEnd=0x78000000u,HeapPage=0x1000u;
 static constexpr size_t MaxAllocation=32u*1024u*1024u,MaxHeapBytes=128u*1024u*1024u;
 static bool rangeFits(uint32_t address,size_t length,uint32_t base,size_t capacity){
  const uint64_t a=address,b=base,e=uint64_t(base)+capacity;
  return a>=b&&uint64_t(a)+length>=a&&uint64_t(a)+length<=e;
 }
public:
 bool reserve(uint32_t base,size_t size){
  if(!size||uint64_t(base)+size>0x100000000ull)return false;
  for(const auto&r:regions_)if(uint64_t(base)<uint64_t(r.base)+r.bytes.size()&&uint64_t(r.base)<uint64_t(base)+size)return false;
  try{Region r{base,std::vector<uint8_t>(size,0)};regions_.push_back(std::move(r));}
  catch(...){return false;}
  return true;
 }
 bool read(uint32_t address,void*out,size_t length)const{
  if(!out&&length)return false;
  for(const auto&r:regions_)if(rangeFits(address,length,r.base,r.bytes.size())){
   std::copy_n(r.bytes.data()+(address-r.base),length,static_cast<uint8_t*>(out));return true;
  }
  return false;
 }
 bool write(uint32_t address,const void*in,size_t length){
  if(!in&&length)return false;
  for(auto&r:regions_)if(rangeFits(address,length,r.base,r.bytes.size())){
   std::copy_n(static_cast<const uint8_t*>(in),length,r.bytes.data()+(address-r.base));return true;
  }
  return false;
 }
 bool contains(uint32_t address,size_t length=1)const{for(const auto&r:regions_)if(rangeFits(address,length,r.base,r.bytes.size()))return true;return false;}
 bool release(uint32_t base){
  auto it=std::find_if(regions_.begin(),regions_.end(),[&](const Region&r){return r.base==base;});
  if(it==regions_.end())return false;regions_.erase(it);return true;
 }
 size_t regionCount()const{return regions_.size();}
 uint32_t allocateGuest(size_t requested){
  if(!requested||requested>MaxAllocation)return 0;
  if(requested>SIZE_MAX-(HeapPage-1u))return 0;
  const size_t rounded=(requested+HeapPage-1u)&~size_t(HeapPage-1u);
  if(rounded>MaxHeapBytes-heapBytes_)return 0;
  for(uint64_t candidate=HeapBegin;candidate+rounded<=HeapEnd;candidate+=HeapPage){
   const uint32_t base=static_cast<uint32_t>(candidate);
   if(!reserve(base,rounded))continue;
   try{heapAllocations_.emplace(base,rounded);}catch(...){release(base);return 0;}
   heapBytes_+=rounded;
   return base;
  }
  return 0;
 }
 bool freeGuest(uint32_t address){
  auto it=heapAllocations_.find(address);
  if(it==heapAllocations_.end())return false;
  const size_t bytes=it->second;
  if(!release(address))return false;
  heapBytes_-=bytes;
  heapAllocations_.erase(it);
  return true;
 }
 size_t guestHeapBytes()const{return heapBytes_;}
 size_t guestHeapAllocationCount()const{return heapAllocations_.size();}
};
}

// CPU/thread kernel scaffolding. Contexts are data-only until a PPC interpreter exists.
#include "kernel_scheduler.hpp"



namespace alliance::kernel {
// Small, explicit syscall boundary for the in-development guest kernel.
// Numeric IDs are project-local, not Xbox 360 ABI-compatible yet.
enum class Syscall:uint32_t { QueryVersion=0,CreateThread=1,SuspendThread=2,ResumeThread=3,TerminateThread=4,CopyGuestMemory=5,QueryThreadCount=6 };
enum class SysStatus:uint32_t { Success=0,InvalidCall=1,InvalidArgument=2,NotFound=3,MemoryFault=4,LimitExceeded=5 };
struct SysResult { SysStatus status=SysStatus::InvalidCall;uint64_t value=0; };
class KernelApi {
 alliance::runtime::AddressSpace& memory_;
 Scheduler& scheduler_;
 static constexpr uint32_t MaxCopy=1u<<20;
public:
 KernelApi(alliance::runtime::AddressSpace& m,Scheduler& s):memory_(m),scheduler_(s){}
 SysResult dispatch(Syscall call,const std::array<uint64_t,4>& a){
  switch(call){
   case Syscall::QueryVersion:return{SysStatus::Success,0x00010000u}; // project runtime 1.0
   case Syscall::CreateThread:{
    PpcContext c{};c.pc=uint32_t(a[1]);c.gpr[1]=a[2];
    uint32_t id=scheduler_.create(uint32_t(a[0]),c);
    return id?SysResult{SysStatus::Success,id}:SysResult{SysStatus::LimitExceeded,0};
   }
   case Syscall::SuspendThread:return scheduler_.suspend(uint32_t(a[0]))?SysResult{SysStatus::Success,0}:SysResult{SysStatus::NotFound,0};
   case Syscall::ResumeThread:return scheduler_.resume(uint32_t(a[0]))?SysResult{SysStatus::Success,0}:SysResult{SysStatus::NotFound,0};
   case Syscall::TerminateThread:return scheduler_.terminate(uint32_t(a[0]))?SysResult{SysStatus::Success,0}:SysResult{SysStatus::NotFound,0};
   case Syscall::QueryThreadCount:return{SysStatus::Success,scheduler_.count()};
   case Syscall::CopyGuestMemory:{
    uint32_t dst=uint32_t(a[0]),src=uint32_t(a[1]),len=uint32_t(a[2]);
    if(!len||len>MaxCopy)return{SysStatus::InvalidArgument,0};
    std::vector<uint8_t> tmp;try{tmp.resize(len);}catch(...){return{SysStatus::LimitExceeded,0};}
    if(!memory_.read(src,tmp.data(),len))return{SysStatus::MemoryFault,0};
    if(!memory_.write(dst,tmp.data(),len))return{SysStatus::MemoryFault,0};
    return{SysStatus::Success,len};
   }
  }
  return{SysStatus::InvalidCall,0};
 }
};
}

namespace alliance::runtime { enum class CpuStatus:uint8_t{Ok,UnsupportedInstruction,MemoryFault}; struct CpuResult{CpuStatus status;uint32_t instruction;}; class PpcInterpreter{ static uint32_t sx16(uint32_t x){return uint32_t(int32_t(int16_t(x)));} static bool rd(const AddressSpace&m,uint32_t a,uint32_t&v){uint8_t b[4];if(!m.read(a,b,4))return false;v=(uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3];return true;} static bool wr(AddressSpace&m,uint32_t a,uint32_t v){uint8_t b[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)};return m.write(a,b,4);} public: CpuResult step(alliance::kernel::PpcContext&c,AddressSpace&m)const{uint32_t i;if(!rd(m,c.pc,i))return{CpuStatus::MemoryFault,0};uint32_t op=i>>26,rt=(i>>21)&31,ra=(i>>16)&31,rb=(i>>11)&31,imm=i&65535,base=ra?uint32_t(c.gpr[ra]):0,ea=base+sx16(imm),next=c.pc+4,target=next;switch(op){case 14:c.gpr[rt]=base+sx16(imm);break;case 15:c.gpr[rt]=base+(sx16(imm)<<16);break;case 24:c.gpr[ra]=uint32_t(c.gpr[rt])|imm;break;case 25:c.gpr[ra]=uint32_t(c.gpr[rt])|(imm<<16);break;case 18:{int32_t d=int32_t(i&0x03fffffc);if(d&0x02000000)d|=int32_t(0xfc000000);target=(i&2)?uint32_t(d):c.pc+uint32_t(d);if(i&1)c.lr=next;break;}case 32:{uint32_t v;if(!rd(m,ea,v))return{CpuStatus::MemoryFault,i};c.gpr[rt]=v;break;}case 36:if(!wr(m,ea,uint32_t(c.gpr[rt])))return{CpuStatus::MemoryFault,i};break;case 31:{uint32_t xo=(i>>1)&1023;if(xo==266)c.gpr[rt]=uint32_t(c.gpr[ra])+uint32_t(c.gpr[rb]);else if(xo==40)c.gpr[rt]=uint32_t(c.gpr[rb])-uint32_t(c.gpr[ra]);else if(xo==444)c.gpr[ra]=uint32_t(c.gpr[rt])|uint32_t(c.gpr[rb]);else return{CpuStatus::UnsupportedInstruction,i};break;}default:return{CpuStatus::UnsupportedInstruction,i};}c.pc=target;return{CpuStatus::Ok,i};}}; }


// Expanded but intentionally partial PPC interpreter. Unknown opcodes fail closed.
namespace alliance::runtime {
class PpcCore {
 static uint32_t sx16(uint32_t v){return uint32_t(int32_t(int16_t(v)));}
 static uint32_t rotl32(uint32_t v,unsigned n){n&=31;return n?(v<<n)|(v>>(32-n)):v;}
 static uint32_t arithmeticShiftRight(uint32_t value,unsigned shift){shift&=31u;if(!shift)return value;uint32_t result=value>>shift;if(value&0x80000000u)result|=(0xffffffffu<<(32u-shift));return result;}
 static uint32_t mask32(unsigned mb,unsigned me){uint32_t m=0;for(unsigned b=0;b<32;++b){bool inside=(mb<=me)?(b>=mb&&b<=me):(b>=mb||b<=me);if(inside)m|=uint32_t(1)<<(31-b);}return m;}
 static void setCrField(alliance::kernel::PpcContext&c,unsigned bf,int32_t lhs,int32_t rhs){uint32_t nibble=lhs<rhs?8u:(lhs>rhs?4u:2u);if(c.xer&0x80000000u)nibble|=1u;unsigned shift=28-((bf&7u)*4);c.cr=(c.cr&~(0xfu<<shift))|(nibble<<shift);}
 static bool load8(const AddressSpace&m,uint32_t a,uint8_t&v){return m.read(a,&v,1);}
 static bool load16(const AddressSpace&m,uint32_t a,uint16_t&v){uint8_t b[2];if(!m.read(a,b,2))return false;v=uint16_t((uint16_t(b[0])<<8)|b[1]);return true;}
 static bool store8(AddressSpace&m,uint32_t a,uint8_t v){return m.write(a,&v,1);}
 static bool store16(AddressSpace&m,uint32_t a,uint16_t v){uint8_t b[2]={uint8_t(v>>8),uint8_t(v)};return m.write(a,b,2);}
 static bool fetch(const AddressSpace&m,uint32_t a,uint32_t&v){uint8_t b[4];if(!m.read(a,b,4))return false;v=(uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3];return true;}
 static bool store32(AddressSpace&m,uint32_t a,uint32_t v){uint8_t b[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)};return m.write(a,b,4);}
 static bool branchCond(alliance::kernel::PpcContext&c,uint32_t bo,uint32_t bi){bool ctr=true,cond=true;if(!(bo&4)){c.ctr-=1;ctr=((c.ctr!=0)^bool(bo&2));}if(!(bo&16)){bool bit=((c.cr>>(31-bi))&1)!=0;cond=(bit==bool(bo&8));}return ctr&&cond;}
public:
 CpuResult step(alliance::kernel::PpcContext&c,AddressSpace&m)const{
  uint32_t ins;if(!fetch(m,c.pc,ins))return{CpuStatus::MemoryFault,0};
  uint32_t op=ins>>26,rt=(ins>>21)&31,ra=(ins>>16)&31,rb=(ins>>11)&31,imm=ins&0xffff,rs=rt;
  uint32_t base=ra?uint32_t(c.gpr[ra]):0,ea=base+sx16(imm),pc=c.pc,next=pc+4,target=next;
  switch(op){
  case 10:{uint32_t bf=(ins>>23)&7;uint32_t lhs=uint32_t(c.gpr[ra]);uint32_t rhs=imm;uint32_t nibble=lhs<rhs?8u:(lhs>rhs?4u:2u);if(c.xer&0x80000000u)nibble|=1u;unsigned sh=28-bf*4;c.cr=(c.cr&~(0xfu<<sh))|(nibble<<sh);break;}
  case 11:{uint32_t bf=(ins>>23)&7;setCrField(c,bf,int32_t(uint32_t(c.gpr[ra])),int32_t(sx16(imm)));break;}
  case 7:c.gpr[rt]=uint32_t(int64_t(int32_t(c.gpr[ra]))*int64_t(int16_t(imm)));break; // mulli
  case 8:{uint32_t lhs=uint32_t(c.gpr[ra]),rhs=sx16(imm);uint64_t sub=uint64_t(~lhs)+rhs+1u;c.gpr[rt]=uint32_t(sub);c.xer=(c.xer&~0x20000000u)|((sub>>32)?0x20000000u:0);break;} // subfic, CA
  case 12:{uint64_t sum=uint64_t(uint32_t(c.gpr[ra]))+sx16(imm);c.gpr[rt]=uint32_t(sum);c.xer=(c.xer&~0x20000000u)|((sum>>32)?0x20000000u:0);break;} // addic
  case 13:{uint64_t sum=uint64_t(uint32_t(c.gpr[ra]))+sx16(imm);c.gpr[rt]=uint32_t(sum);c.xer=(c.xer&~0x20000000u)|((sum>>32)?0x20000000u:0);uint32_t v=uint32_t(sum),nib=int32_t(v)<0?8u:(v?4u:2u);if(c.xer&0x80000000u)nib|=1u;c.cr=(c.cr&0x0fffffff)|(nib<<28);break;} // addic.
  case 14:c.gpr[rt]=base+sx16(imm);break;
  case 15:c.gpr[rt]=base+(sx16(imm)<<16);break;
  case 24:c.gpr[ra]=uint32_t(c.gpr[rs])|imm;break;
  case 25:c.gpr[ra]=uint32_t(c.gpr[rs])|(imm<<16);break;
  case 26:c.gpr[ra]=uint32_t(c.gpr[rs])^(imm<<16);break;
  case 27:c.gpr[ra]=uint32_t(c.gpr[rs])^imm;break;
  case 28:{uint32_t v=uint32_t(c.gpr[rs])&imm;c.gpr[ra]=v;uint32_t nib=int32_t(v)<0?8u:(v?4u:2u);if(c.xer&0x80000000u)nib|=1u;c.cr=(c.cr&0x0fffffff)|(nib<<28);break;}
  case 29:{uint32_t v=uint32_t(c.gpr[rs])&(imm<<16);c.gpr[ra]=v;uint32_t nib=int32_t(v)<0?8u:(v?4u:2u);if(c.xer&0x80000000u)nib|=1u;c.cr=(c.cr&0x0fffffff)|(nib<<28);break;}
  case 20:{unsigned sh=(ins>>11)&31,mb=(ins>>6)&31,me=(ins>>1)&31;uint32_t mask=mask32(mb,me),rot=rotl32(uint32_t(c.gpr[rs]),sh);c.gpr[ra]=(uint32_t(c.gpr[ra])&~mask)|(rot&mask);break;}
  case 21:{unsigned sh=(ins>>11)&31,mb=(ins>>6)&31,me=(ins>>1)&31; c.gpr[ra]=rotl32(uint32_t(c.gpr[rs]),sh)&mask32(mb,me);break;}
  case 23:{unsigned sh=uint32_t(c.gpr[rb])&31,mb=(ins>>6)&31,me=(ins>>1)&31;c.gpr[ra]=rotl32(uint32_t(c.gpr[rs]),sh)&mask32(mb,me);break;}
  case 18:{int32_t d=int32_t(ins&0x03fffffc);if(d&0x02000000)d|=int32_t(0xfc000000);target=(ins&2)?uint32_t(d):pc+uint32_t(d);if(ins&1)c.lr=next;break;}
  case 16:{int32_t d=int16_t(ins&0xfffc);if(branchCond(c,(ins>>21)&31,(ins>>16)&31)){target=(ins&2)?uint32_t(d):pc+uint32_t(d);if(ins&1)c.lr=next;}break;}
  case 32:case 33:{uint32_t v;if(!fetch(m,ea,v))return{CpuStatus::MemoryFault,ins};c.gpr[rt]=v;if(op==33){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;}
  case 34:case 35:{uint8_t v;if(!load8(m,ea,v))return{CpuStatus::MemoryFault,ins};c.gpr[rt]=v;if(op==35){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;}
  case 40:case 41:{uint16_t v;if(!load16(m,ea,v))return{CpuStatus::MemoryFault,ins};c.gpr[rt]=v;if(op==41){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;}
  case 42:case 43:{uint16_t v;if(!load16(m,ea,v))return{CpuStatus::MemoryFault,ins};c.gpr[rt]=uint32_t(int32_t(int16_t(v)));if(op==43){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;}
  case 36:case 37:if(!store32(m,ea,uint32_t(c.gpr[rt])))return{CpuStatus::MemoryFault,ins};if(op==37){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;
  case 38:case 39:if(!store8(m,ea,uint8_t(c.gpr[rt])))return{CpuStatus::MemoryFault,ins};if(op==39){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;
  case 44:case 45:if(!store16(m,ea,uint16_t(c.gpr[rt])))return{CpuStatus::MemoryFault,ins};if(op==45){if(!ra)return{CpuStatus::UnsupportedInstruction,ins};c.gpr[ra]=ea;}break;
  case 48:{uint32_t raw;if(!fetch(m,ea,raw))return{CpuStatus::MemoryFault,ins};float f;std::memcpy(&f,&raw,4);c.fpr[rt]=double(f);break;}
  case 50:{uint8_t b[8];if(!m.read(ea,b,8))return{CpuStatus::MemoryFault,ins};uint64_t raw=0;for(uint8_t v:b)raw=(raw<<8)|v;std::memcpy(&c.fpr[rt],&raw,8);break;}
  case 52:{float f=float(c.fpr[rt]);uint32_t raw;std::memcpy(&raw,&f,4);if(!store32(m,ea,raw))return{CpuStatus::MemoryFault,ins};break;}
  case 54:{uint64_t raw;std::memcpy(&raw,&c.fpr[rt],8);uint8_t b[8];for(int j=7;j>=0;--j){b[j]=uint8_t(raw);raw>>=8;}if(!m.write(ea,b,8))return{CpuStatus::MemoryFault,ins};break;}
  case 59:case 63:{unsigned xo=(ins>>1)&31;unsigned frt=(ins>>21)&31,fra=(ins>>16)&31,frb=(ins>>11)&31,frc=(ins>>6)&31;double a=c.fpr[fra],b=c.fpr[frb],v=0;switch(xo){case 18:v=a/b;break;case 20:v=a-b;break;case 21:v=a+b;break;case 25:v=a*c.fpr[frc];break;case 12:v=double(float(a));break;default:return{CpuStatus::UnsupportedInstruction,ins};}if(op==59)v=double(float(v));c.fpr[frt]=v;if(ins&1){uint32_t nib=(std::isnan(v)?1u:(v<0?8u:(v>0?4u:2u)));c.cr=(c.cr&0x0fffffff)|(nib<<28);}break;}
  case 31:{uint32_t xo=(ins>>1)&1023;bool rc=(ins&1)!=0;auto record=[&](uint32_t v){uint32_t nib=int32_t(v)<0?8u:(v?4u:2u);if(c.xer&0x80000000u)nib|=1u;c.cr=(c.cr&0x0fffffff)|(nib<<28);};switch(xo){
   case 0:case 32:{uint32_t bf=(ins>>23)&7,l=uint32_t(c.gpr[ra]),r=uint32_t(c.gpr[rb]);bool uns=(xo==32);uint32_t nib=uns?(l<r?8u:(l>r?4u:2u)):(int32_t(l)<int32_t(r)?8u:(int32_t(l)>int32_t(r)?4u:2u));if(c.xer&0x80000000u)nib|=1u;unsigned sh=28-bf*4;c.cr=(c.cr&~(0xfu<<sh))|(nib<<sh);break;}
   case 8:{uint32_t a=uint32_t(c.gpr[ra]),b=uint32_t(c.gpr[rb]);uint64_t sub=uint64_t(~a)+b+1u;c.gpr[rt]=uint32_t(sub);c.xer=(c.xer&~0x20000000u)|((sub>>32)?0x20000000u:0);if(rc)record(uint32_t(sub));break;}
   case 10:{uint64_t sum=uint64_t(uint32_t(c.gpr[ra]))+uint32_t(c.gpr[rb]);c.gpr[rt]=uint32_t(sum);c.xer=(c.xer&~0x20000000u)|((sum>>32)?0x20000000u:0);if(rc)record(uint32_t(sum));break;}
   case 138:{uint64_t sum=uint64_t(uint32_t(c.gpr[ra]))+uint32_t(c.gpr[rb])+((c.xer>>29)&1u);c.gpr[rt]=uint32_t(sum);c.xer=(c.xer&~0x20000000u)|((sum>>32)?0x20000000u:0);if(rc)record(uint32_t(sum));break;}
   case 136:{uint64_t sub=uint64_t(~uint32_t(c.gpr[ra]))+uint32_t(c.gpr[rb])+((c.xer>>29)&1u);c.gpr[rt]=uint32_t(sub);c.xer=(c.xer&~0x20000000u)|((sub>>32)?0x20000000u:0);if(rc)record(uint32_t(sub));break;}
   case 235:{uint32_t v=uint32_t(int64_t(int32_t(c.gpr[ra]))*int64_t(int32_t(c.gpr[rb])));c.gpr[rt]=v;if(rc)record(v);break;}
   case 491:{int32_t a=int32_t(c.gpr[ra]),b=int32_t(c.gpr[rb]);uint32_t v=(b==0||(a==INT32_MIN&&b==-1))?0:uint32_t(a/b);c.gpr[rt]=v;if(rc)record(v);break;}
   case 459:{uint32_t a=uint32_t(c.gpr[ra]),b=uint32_t(c.gpr[rb]);uint32_t v=b?a/b:0;c.gpr[rt]=v;if(rc)record(v);break;}
   case 26:{uint32_t v=uint32_t(c.gpr[rt]);c.gpr[ra]=v?uint32_t(std::countl_zero(v)):32u;if(rc)record(uint32_t(c.gpr[ra]));break;}
   case 124:c.gpr[ra]=~(uint32_t(c.gpr[rt])|uint32_t(c.gpr[rb]));if(rc)record(uint32_t(c.gpr[ra]));break;
   case 284:c.gpr[ra]=~(uint32_t(c.gpr[rt])^uint32_t(c.gpr[rb]));if(rc)record(uint32_t(c.gpr[ra]));break;
   case 476:c.gpr[ra]=~(uint32_t(c.gpr[rt])&uint32_t(c.gpr[rb]));if(rc)record(uint32_t(c.gpr[ra]));break;
   case 266:c.gpr[rt]=uint32_t(c.gpr[ra])+uint32_t(c.gpr[rb]);if(rc)record(uint32_t(c.gpr[rt]));break;
   case 40:c.gpr[rt]=uint32_t(c.gpr[rb])-uint32_t(c.gpr[ra]);if(rc)record(uint32_t(c.gpr[rt]));break;
   case 444:c.gpr[ra]=uint32_t(c.gpr[rt])|uint32_t(c.gpr[rb]);if(rc)record(uint32_t(c.gpr[ra]));break;
   case 28:c.gpr[ra]=uint32_t(c.gpr[rt])&uint32_t(c.gpr[rb]);if(rc)record(uint32_t(c.gpr[ra]));break;
   case 316:c.gpr[ra]=uint32_t(c.gpr[rt])^uint32_t(c.gpr[rb]);if(rc)record(uint32_t(c.gpr[ra]));break;
   case 24:c.gpr[ra]=uint32_t(c.gpr[rt])<<(c.gpr[rb]&31);if(rc)record(uint32_t(c.gpr[ra]));break;
   case 536:c.gpr[ra]=uint32_t(c.gpr[rt])>>(c.gpr[rb]&31);if(rc)record(uint32_t(c.gpr[ra]));break;
   case 792:{int32_t v=int32_t(c.gpr[rt]);unsigned sh=uint32_t(c.gpr[rb])&31;uint32_t out=arithmeticShiftRight(uint32_t(v),sh);bool carry=v<0&&sh&&(uint32_t(v)&((uint32_t(1)<<sh)-1u));c.gpr[ra]=out;c.xer=(c.xer&~0x20000000u)|(carry?0x20000000u:0);if(rc)record(out);break;} case 824:{int32_t v=int32_t(c.gpr[rt]);unsigned sh=(ins>>11)&31;uint32_t out=arithmeticShiftRight(uint32_t(v),sh);bool carry=v<0&&sh&&(uint32_t(v)&((uint32_t(1)<<sh)-1u));c.gpr[ra]=out;c.xer=(c.xer&~0x20000000u)|(carry?0x20000000u:0);if(rc)record(out);break;}
   case 19:target=uint32_t(c.lr)&~3u;if(ins&1)c.lr=next;break;
   case 528:target=uint32_t(c.ctr)&~3u;if(ins&1)c.lr=next;break;
   default:return{CpuStatus::UnsupportedInstruction,ins};}break;}
  default:return{CpuStatus::UnsupportedInstruction,ins};
  }
  c.pc=target;return{CpuStatus::Ok,ins};
 }
};
}
 
// Cooperative guest execution bridge: schedules a kernel thread and advances its
// PPC context through bounded instruction quanta. Faults stop that guest thread.
namespace alliance::runtime {
enum class ImportDispatchStatus:uint8_t{NotThunk,Handled,NotImplemented};
class GuestImportDispatcher {
public:
 virtual ~GuestImportDispatcher()=default;
 virtual ImportDispatchStatus dispatch(uint32_t guestAddress,alliance::kernel::PpcContext&context,AddressSpace&memory)const=0;
};
enum class ExecutionStop:uint8_t{QuantumComplete,NoRunnableThread,ThreadBlocked,ThreadSuspended,ThreadYielded,ThreadTerminated,MemoryFault,UnsupportedInstruction,ImportNotImplemented};
struct ExecutionReport{ExecutionStop stop=ExecutionStop::NoRunnableThread;uint32_t threadId=0,instructions=0,faultInstruction=0;};
class ExecutionLoop{
 PpcCore cpu_; alliance::kernel::Scheduler& scheduler_; AddressSpace& memory_;GuestImportDispatcher*imports_=nullptr;
 static ExecutionStop stateStop(alliance::kernel::ThreadState state){
  using alliance::kernel::ThreadState;
  switch(state){
   case ThreadState::Waiting:return ExecutionStop::ThreadBlocked;
   case ThreadState::Suspended:return ExecutionStop::ThreadSuspended;
   case ThreadState::Ready:return ExecutionStop::ThreadYielded;
   case ThreadState::Terminated:return ExecutionStop::ThreadTerminated;
   default:return ExecutionStop::QuantumComplete;
  }
 }
public:
 ExecutionLoop(alliance::kernel::Scheduler& s,AddressSpace& m,GuestImportDispatcher*imports=nullptr):scheduler_(s),memory_(m),imports_(imports){}
 ExecutionReport runQuantum(uint32_t budget=1000){
  // One scheduler tick per guest quantum, including idle quanta, so timed waits progress.
  scheduler_.tick();
  if(!budget)return{ExecutionStop::QuantumComplete,0,0,0};
  auto*t=scheduler_.schedule();if(!t)return{ExecutionStop::NoRunnableThread,0,0,0};
  const uint32_t id=t->id;auto*live=scheduler_.thread(id);if(!live)return{ExecutionStop::NoRunnableThread,0,0,0};
  uint32_t executed=0;
  while(executed<budget){
   if(live->state!=alliance::kernel::ThreadState::Running)
    return{stateStop(live->state),id,executed,0};
   if(imports_){
    auto dispatch=imports_->dispatch(live->context.pc,live->context,memory_);
    if(dispatch==ImportDispatchStatus::Handled){
     ++executed; // A handled import consumes guest execution budget too.
     if(live->state!=alliance::kernel::ThreadState::Running)
      return{stateStop(live->state),id,executed,0};
     continue;
    }
    if(dispatch==ImportDispatchStatus::NotImplemented){
     uint32_t pc=live->context.pc;scheduler_.terminate(id);
     return{ExecutionStop::ImportNotImplemented,id,executed,pc};
    }
   }
   auto result=cpu_.step(live->context,memory_);
   if(result.status==CpuStatus::MemoryFault){scheduler_.terminate(id);return{ExecutionStop::MemoryFault,id,executed,result.instruction};}
   if(result.status==CpuStatus::UnsupportedInstruction){scheduler_.terminate(id);return{ExecutionStop::UnsupportedInstruction,id,executed,result.instruction};}
   ++executed;
  }
  return{ExecutionStop::QuantumComplete,id,executed,0};
 }
};
}


// Xbox 360 GPU is not emulated here: this deterministic software command processor
// is a testable abstraction for render-state and framebuffer plumbing.

// Xenos command processor (PM4-style packet front-end). This provides real
// packet decoding/register state and fault reporting; it is not yet a full
// shader/ROP implementation or cycle-accurate Xenos.
namespace alliance::xenos {
enum class Fault:uint8_t{None,TruncatedPacket,RegisterOutOfRange,UnsupportedOpcode,CommandBudget};
struct Result{Fault fault=Fault::None;size_t consumed=0;uint32_t packet=0;};
class CommandProcessor {
 static constexpr size_t RegisterCount=0x5000;
 std::array<uint32_t,RegisterCount> regs{};
 uint64_t packets=0,drawCalls=0;
 uint32_t lastFaultWord=0;
 static uint32_t type(uint32_t h){return h>>30;}
 static uint32_t count(uint32_t h){return ((h>>16)&0x3fff)+1;}
 static uint32_t regIndex(uint32_t h){return h&0x7fff;}
 static uint32_t opcode(uint32_t h){return (h>>8)&0xff;}
 bool writeReg(uint32_t index,uint32_t value){if(index>=regs.size())return false;regs[index]=value;return true;}
public:
 Result execute(const uint32_t*words,size_t length,size_t budget=100000){
  Result out{};if(!words&&length){out.fault=Fault::TruncatedPacket;return out;}
  size_t p=0;while(p<length){
   if(out.packet>=budget){out.fault=Fault::CommandBudget;out.consumed=p;return out;}
   uint32_t h=words[p++],t=type(h);++out.packet;++packets;
   if(t==2)continue; // NOP
   if(t==0){size_t n=count(h);uint32_t base=regIndex(h);if(n>length-p){out.fault=Fault::TruncatedPacket;lastFaultWord=h;break;}
    for(size_t i=0;i<n;++i)if(!writeReg(base+uint32_t(i),words[p+i])){out.fault=Fault::RegisterOutOfRange;lastFaultWord=h;break;}
    if(out.fault!=Fault::None)break;p+=n;continue;
   }
   if(t==1){if(length-p<1){out.fault=Fault::TruncatedPacket;lastFaultWord=h;break;}
    uint32_t a=(h>> 0)&0x7ff,b=(h>>11)&0x7ff;if(!writeReg(a,words[p])||!writeReg(b,words[p])){out.fault=Fault::RegisterOutOfRange;lastFaultWord=h;break;}++p;continue;
   }
   if(t==3){size_t n=count(h);uint32_t op=opcode(h);if(n>length-p){out.fault=Fault::TruncatedPacket;lastFaultWord=h;break;}
    // Recognized packet families: event/state synchronization, draw initiators,
    // and register writes. Draw packets are accounted for; vertex fetch/shaders
    // are intentionally not fabricated until their real semantics are added.
    switch(op){
     case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: break;
     case 0x2d: case 0x2e: case 0x2f: ++drawCalls;break;
     case 0x68: if(n>=2){uint32_t base=words[p]&0x7fff;for(size_t i=1;i<n;++i)if(!writeReg(base+uint32_t(i-1),words[p+i])){out.fault=Fault::RegisterOutOfRange;break;}}break;
     default: out.fault=Fault::UnsupportedOpcode;lastFaultWord=h;break;
    }
    if(out.fault!=Fault::None)break;p+=n;continue;
   }
   out.fault=Fault::UnsupportedOpcode;lastFaultWord=h;break;
  }
  out.consumed=p;return out;
 }
 uint32_t reg(uint32_t i)const{return i<regs.size()?regs[i]:0;}
 uint64_t packetCount()const{return packets;}
 uint64_t drawCount()const{return drawCalls;}
 uint32_t lastFault()const{return lastFaultWord;}
 void reset(){regs.fill(0);packets=drawCalls=0;lastFaultWord=0;}
};
}

// Xenos vertex-fetch layer: guest-addressed buffers, explicit format/stride,
// endian-safe scalar reads, and bounded vertex decoding. Shader execution follows.
namespace alliance::xenos {
enum class VertexFormat:uint8_t{Float1,Float2,Float3,Float4,UByte4, UByte4N,Short2,Short2N,Short4,Short4N};
struct VertexAttribute{uint32_t offset=0;VertexFormat format=VertexFormat::Float4;};
struct Vertex{float x=0,y=0,z=0,w=1;};
class VertexFetch {
 static bool readBE32(const alliance::runtime::AddressSpace&m,uint32_t a,uint32_t&v){uint8_t b[4];if(!m.read(a,b,4))return false;v=(uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3];return true;}
 static bool readBE16(const alliance::runtime::AddressSpace&m,uint32_t a,uint16_t&v){uint8_t b[2];if(!m.read(a,b,2))return false;v=uint16_t((uint16_t(b[0])<<8)|b[1]);return true;}
 static bool scalar(const alliance::runtime::AddressSpace&m,uint32_t a,float&f){uint32_t bits;if(!readBE32(m,a,bits))return false;std::memcpy(&f,&bits,4);return true;}
public:
 static bool fetch(const alliance::runtime::AddressSpace&m,uint32_t base,uint32_t stride,uint32_t index,const VertexAttribute&attr,Vertex&out){
  if(!stride||uint64_t(base)+uint64_t(index)*stride+attr.offset>0xffffffffull)return false;
  uint32_t a=base+index*stride+attr.offset;float v[4]={0,0,0,1};unsigned n=0;
  switch(attr.format){
   case VertexFormat::Float1:n=1;break;case VertexFormat::Float2:n=2;break;case VertexFormat::Float3:n=3;break;case VertexFormat::Float4:n=4;break;
   case VertexFormat::UByte4:case VertexFormat::UByte4N:case VertexFormat::Short2:case VertexFormat::Short2N:case VertexFormat::Short4:case VertexFormat::Short4N:{
    n=(attr.format==VertexFormat::Short2||attr.format==VertexFormat::Short2N)?2:4;
    for(unsigned i=0;i<n;++i){if(attr.format==VertexFormat::UByte4||attr.format==VertexFormat::UByte4N){uint8_t b;if(!m.read(a+i,&b,1))return false;v[i]=attr.format==VertexFormat::UByte4N?float(b)/255.0f:float(b);}else{uint16_t b;if(!readBE16(m,a+i*2,b))return false;int16_t q=int16_t(b);v[i]=(attr.format==VertexFormat::Short2N||attr.format==VertexFormat::Short4N)?std::max(-1.0f,float(q)/32767.0f):float(q);}}
    break;
   }
  }
  if(attr.format==VertexFormat::Float1||attr.format==VertexFormat::Float2||attr.format==VertexFormat::Float3||attr.format==VertexFormat::Float4)for(unsigned i=0;i<n;++i)if(!scalar(m,a+i*4,v[i]))return false;
  out={v[0],v[1],v[2],v[3]};return true;
 }
};
}

// Software vertex stage and triangle setup. This is a deterministic fixed-function
// fallback scaffold; Xbox 360 microcode shader decoding is not implied.
namespace alliance::xenos {
struct Vec4 {float x=0,y=0,z=0,w=1;};
struct ScreenVertex {float x=0,y=0,z=0;uint32_t color=0xffffffff;};
struct Viewport {float x=0,y=0,width=640,height=480,minZ=0,maxZ=1;};
class VertexTransform {
 static bool finite(const Vec4&v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::isfinite(v.w);}
public:
 static bool viewportTransform(const Vec4&clip,const Viewport&vp,ScreenVertex&out){
  if(!finite(clip)||std::abs(clip.w)<1e-20f||vp.width<=0||vp.height<=0)return false;
  float iw=1.0f/clip.w,nx=clip.x*iw,ny=clip.y*iw,nz=clip.z*iw;
  if(!std::isfinite(nx)||!std::isfinite(ny)||!std::isfinite(nz))return false;
  out.x=vp.x+(nx+1.0f)*0.5f*vp.width;
  out.y=vp.y+(1.0f-ny)*0.5f*vp.height;
  out.z=vp.minZ+nz*(vp.maxZ-vp.minZ);return true;
 }
 static Vec4 passthrough(const alliance::xenos::Vertex&v){return{v.x,v.y,v.z,v.w};}
};
struct PrimitiveAssembler {
 static size_t triangleList(const ScreenVertex*vertices,size_t count,size_t*outIndices,size_t capacity){
  if(!vertices||!outIndices)return 0;size_t triangles=count/3,needed=triangles*3;if(capacity<needed)return 0;
  for(size_t i=0;i<needed;++i)outIndices[i]=i;return needed;
 }
 static size_t triangleStrip(const ScreenVertex*vertices,size_t count,size_t*outIndices,size_t capacity){
  if(!vertices||!outIndices||count<3)return 0;size_t needed=(count-2)*3;if(capacity<needed)return 0;
  size_t p=0;for(size_t i=0;i<count-2;++i){if(i&1){outIndices[p++]=i+1;outIndices[p++]=i;outIndices[p++]=i+2;}else{outIndices[p++]=i;outIndices[p++]=i+1;outIndices[p++]=i+2;}}return p;
 }
};
}

// Explicit, bounded shader micro-VM groundwork: instruction representation,
// register files, constant bank and deterministic ALU. Not a decoder for native
// Xbox 360 shader microcode yet; instructions are translated into this IR.
namespace alliance::xenos::shader {
enum class Op:uint8_t{Mov,Add,Mul,Mad,Min,Max,Dot3,Dot4,Rcp,Rsq,Abs,Floor,Fract,Saturate,Swizzle,End};
struct Operand{uint8_t reg=0;bool constant=false;uint8_t lane=0;};
struct Instruction{Op op=Op::End;uint8_t dst=0;Operand a{},b{},c{};uint8_t mask=0xf;};
struct Vec4{float v[4]={0,0,0,0};};
enum class Status:uint8_t{Ok,NoEnd,InvalidRegister,NonFinite};
struct RunResult{Status status=Status::Ok;size_t executed=0;};
class Machine{
 std::array<Vec4,128> r{};std::array<Vec4,256> k{};Vec4 output{};
 static float clean(float x){return std::isfinite(x)?x:0.0f;}
 const Vec4& source(Operand o)const{return o.constant?k[o.reg]:r[o.reg];}
public:
 void setReg(unsigned i,Vec4 v){if(i<r.size())r[i]=v;}
 void setConstant(unsigned i,Vec4 v){if(i<k.size())k[i]=v;}
 const Vec4& reg(unsigned i)const{return r[i&127];}
 const Vec4& result()const{return output;}
 RunResult run(const Instruction*code,size_t count,size_t budget=4096){
  if(!code)return{Status::NoEnd,0};size_t n=std::min(count,budget);
  for(size_t pc=0;pc<n;++pc){const auto&i=code[pc];if(i.op==Op::End)return{Status::Ok,pc+1};
   if(i.dst>=r.size()||i.a.reg>=(i.a.constant?k.size():r.size())||i.b.reg>=(i.b.constant?k.size():r.size())||i.c.reg>=(i.c.constant?k.size():r.size()))return{Status::InvalidRegister,pc};
   Vec4 a=source(i.a),b=source(i.b),c=source(i.c),v{};
   float d=0;switch(i.op){
    case Op::Mov:v=a;break;case Op::Add:for(int l=0;l<4;++l)v.v[l]=a.v[l]+b.v[l];break;
    case Op::Mul:for(int l=0;l<4;++l)v.v[l]=a.v[l]*b.v[l];break;
    case Op::Mad:for(int l=0;l<4;++l)v.v[l]=a.v[l]*b.v[l]+c.v[l];break;
    case Op::Min:for(int l=0;l<4;++l)v.v[l]=std::min(a.v[l],b.v[l]);break;
    case Op::Max:for(int l=0;l<4;++l)v.v[l]=std::max(a.v[l],b.v[l]);break;
    case Op::Dot3:d=a.v[0]*b.v[0]+a.v[1]*b.v[1]+a.v[2]*b.v[2];for(float&x:v.v)x=d;break;
    case Op::Dot4:d=a.v[0]*b.v[0]+a.v[1]*b.v[1]+a.v[2]*b.v[2]+a.v[3]*b.v[3];for(float&x:v.v)x=d;break;
    case Op::Rcp:for(int l=0;l<4;++l)v.v[l]=std::abs(a.v[l])<1e-30f?0:1.0f/a.v[l];break;
    case Op::Rsq:for(int l=0;l<4;++l)v.v[l]=a.v[l]<=0?0:1.0f/std::sqrt(a.v[l]);break;
    case Op::Abs:for(int l=0;l<4;++l)v.v[l]=std::abs(a.v[l]);break;
    case Op::Floor:for(int l=0;l<4;++l)v.v[l]=std::floor(a.v[l]);break;
    case Op::Fract:for(int l=0;l<4;++l)v.v[l]=a.v[l]-std::floor(a.v[l]);break;
    case Op::Saturate:for(int l=0;l<4;++l)v.v[l]=std::clamp(a.v[l],0.0f,1.0f);break;
    case Op::Swizzle:for(int l=0;l<4;++l)v.v[l]=a.v[(i.a.lane+l)&3];break;
    default:return{Status::NoEnd,pc};
   }
   for(int l=0;l<4;++l){v.v[l]=clean(v.v[l]);if(i.mask&(1<<l))r[i.dst].v[l]=v.v[l];}
   output=r[i.dst];
  }
  return{count>budget?Status::NoEnd:Status::NoEnd,n};
 }
};
}

namespace alliance::gpu {
enum class Opcode:uint8_t{SetColor,Clear,FillRect,Present,Triangle};
struct Command{Opcode op;uint32_t a=0,b=0,c=0,d=0,e=0,f=0,g=0;};
class SoftwareDevice{
 uint32_t width_,height_;std::vector<uint32_t> pixels_;std::deque<Command> queue_;uint32_t color_=0xffeeeeee;uint64_t frames_=0;
public:
 SoftwareDevice(uint32_t w,uint32_t h):width_(w),height_(h){if(w&&h&&uint64_t(w)*h<=16*1024*1024)pixels_.assign(size_t(w)*h,0xff000000);else width_=height_=0;}
 bool submit(Command cmd){if(queue_.size()>=65536||!width_||!height_)return false;try{queue_.push_back(cmd);}catch(...){return false;}return true;}
 bool submitTriangle(int x0,int y0,int x1,int y1,int x2,int y2,uint32_t color){Command q{Opcode::Triangle,uint32_t(x0),uint32_t(y0),uint32_t(x1),uint32_t(y1),uint32_t(x2),uint32_t(y2),color};return submit(q);}
 size_t execute(size_t budget=4096){size_t done=0;while(done<budget&&!queue_.empty()){Command q=queue_.front();queue_.pop_front();++done;switch(q.op){
  case Opcode::SetColor:color_=q.a;break;
  case Opcode::Clear:std::fill(pixels_.begin(),pixels_.end(),q.a);break;
  case Opcode::FillRect:{uint64_t x0=q.a,y0=q.b,x1=std::min<uint64_t>(width_,x0+q.c),y1=std::min<uint64_t>(height_,y0+q.d);x0=std::min<uint64_t>(x0,width_);y0=std::min<uint64_t>(y0,height_);for(uint64_t y=y0;y<y1;++y)std::fill(pixels_.begin()+y*width_+x0,pixels_.begin()+y*width_+x1,color_);break;}
  case Opcode::Triangle:{int x0=int(q.a),y0=int(q.b),x1=int(q.c),y1=int(q.d),x2=int(q.e),y2=int(q.f);int minX=std::max(0,std::min({x0,x1,x2})),maxX=std::min(int(width_)-1,std::max({x0,x1,x2}));int minY=std::max(0,std::min({y0,y1,y2})),maxY=std::min(int(height_)-1,std::max({y0,y1,y2}));auto edge=[](int ax,int ay,int bx,int by,int px,int py)->int64_t{return int64_t(px-ax)*(by-ay)-int64_t(py-ay)*(bx-ax);};int64_t area=edge(x0,y0,x1,y1,x2,y2);if(area)for(int y=minY;y<=maxY;++y)for(int x=minX;x<=maxX;++x){int64_t w0=edge(x1,y1,x2,y2,x,y),w1=edge(x2,y2,x0,y0,x,y),w2=edge(x0,y0,x1,y1,x,y);if((area>0&&w0>=0&&w1>=0&&w2>=0)||(area<0&&w0<=0&&w1<=0&&w2<=0))pixels_[size_t(y)*width_+x]=q.g;}break;}
  case Opcode::Present:++frames_;break;
 }}return done;}
 const uint32_t* framebuffer()const{return pixels_.data();}uint32_t width()const{return width_;}uint32_t height()const{return height_;}uint64_t presentedFrames()const{return frames_;}size_t pending()const{return queue_.size();}
};
}


// Incremental VMX128 register-bank and helper layer. This is data-path groundwork,
// not a claim of full instruction decoding or Xbox VMX128 compatibility.
namespace alliance::runtime {
struct Vec128 { uint64_t hi=0,lo=0; };
class Vmx128State {
 std::array<Vec128,128> vr{};
 static Vec128 bitXor(Vec128 a,Vec128 b){return{a.hi^b.hi,a.lo^b.lo};}
 static Vec128 bitAnd(Vec128 a,Vec128 b){return{a.hi&b.hi,a.lo&b.lo};}
 static Vec128 addU8(Vec128 a,Vec128 b){
  Vec128 r{};uint8_t aa[16],bb[16],rr[16];
  std::memcpy(aa,&a,16);std::memcpy(bb,&b,16);
  for(unsigned i=0;i<16;++i)rr[i]=uint8_t(aa[i]+bb[i]);
  std::memcpy(&r,rr,16);return r;
 }
public:
 const Vec128& read(unsigned i)const{return vr[i&127];}
 void write(unsigned i,Vec128 v){vr[i&127]=v;}
 void vxor(unsigned d,unsigned a,unsigned b){write(d,bitXor(read(a),read(b)));}
 void vand(unsigned d,unsigned a,unsigned b){write(d,bitAnd(read(a),read(b)));}
 void vaddubm(unsigned d,unsigned a,unsigned b){write(d,addU8(read(a),read(b)));}
};
}
namespace alliance::gpu {
struct Texture {uint32_t width=0,height=0;std::vector<uint32_t> rgba;};
class TextureUnit {
 std::vector<Texture> textures;
public:
 int create(uint32_t w,uint32_t h,const uint32_t*src,size_t count){
  if(!w||!h||uint64_t(w)*h>16*1024*1024||count<size_t(w)*h||!src)return -1;
  try{Texture t;t.width=w;t.height=h;t.rgba.assign(src,src+size_t(w)*h);textures.push_back(std::move(t));}
  catch(...){return -1;}return int(textures.size()-1);
 }
 const Texture* get(size_t id)const{return id<textures.size()?&textures[id]:nullptr;}
 static uint32_t blendSrcOver(uint32_t src,uint32_t dst){
  uint32_t a=src>>24,ia=255-a;uint32_t r=((src>>16&255)*a+(dst>>16&255)*ia+127)/255;
  uint32_t g=((src>>8&255)*a+(dst>>8&255)*ia+127)/255;
  uint32_t b=((src&255)*a+(dst&255)*ia+127)/255;
  uint32_t da=dst>>24,oa=a+(da*ia+127)/255;return(oa<<24)|(r<<16)|(g<<8)|b;
 }
 static uint32_t sampleNearest(const Texture&t,float u,float v){
  if(!t.width||!t.height||t.rgba.empty())return 0;
  u=std::max(0.0f,std::min(1.0f,u));v=std::max(0.0f,std::min(1.0f,v));
  uint32_t x=std::min(t.width-1,uint32_t(u*(t.width-1))),y=std::min(t.height-1,uint32_t(v*(t.height-1)));
  return t.rgba[size_t(y)*t.width+x];
 }
};
}
 
// Pixel-stage software fallback with depth test, texture modulation and alpha test.
// Native Xenos pixel-shader microcode still requires its own decoder/compiler.
namespace alliance::xenos {
struct PixelInput{uint32_t color=0xffffffff;float u=0,v=0,z=0;};
enum class PixelMode:uint8_t{Solid,Texture,Modulate,AlphaTest};
struct PixelState{PixelMode mode=PixelMode::Solid;uint32_t solid=0xffffffff;float alphaRef=0.5f;bool depthTest=true,depthWrite=true,blend=true;};
class PixelStage{
 static uint32_t modulate(uint32_t a,uint32_t b){uint32_t o=0;for(unsigned sh:{0u,8u,16u,24u})o|=(((a>>sh&255)*(b>>sh&255)+127)/255)<<sh;return o;}
public:
 static bool shade(const PixelInput&i,const PixelState&s,const alliance::gpu::TextureUnit&textures,size_t texId,uint32_t&out){
  uint32_t c=s.mode==PixelMode::Solid?s.solid:i.color;
  if(s.mode==PixelMode::Texture||s.mode==PixelMode::Modulate){auto*t=textures.get(texId);if(!t)return false;uint32_t tex=alliance::gpu::TextureUnit::sampleNearest(*t,i.u,i.v);c=s.mode==PixelMode::Texture?tex:modulate(i.color,tex);}
  if(s.mode==PixelMode::AlphaTest&&float(c>>24)/255.0f<s.alphaRef)return false;
  out=c;return true;
 }
};
class DepthSurface{
 uint32_t w=0,h=0;std::vector<float> depth;
public:
 DepthSurface(uint32_t width,uint32_t height):w(width),h(height){if(width&&height&&uint64_t(width)*height<=16*1024*1024)depth.assign(size_t(width)*height,1.0f);else w=h=0;}
 void clear(float z=1.0f){std::fill(depth.begin(),depth.end(),z);}
 bool testAndWrite(uint32_t x,uint32_t y,float z,bool test,bool write){if(x>=w||y>=h||!std::isfinite(z)||depth.empty())return false;size_t p=size_t(y)*w+x;if(test&&z>depth[p])return false;if(write)depth[p]=z;return true;}
 uint32_t width()const{return w;}uint32_t height()const{return h;}
};
}

 
// Integrated bounded software raster pipeline: triangle coverage -> interpolated
// pixel inputs -> PixelStage -> depth -> optional source-over -> color target.
// This is a functional fallback/reference path, not native Xenos hardware emulation.
namespace alliance::xenos {
struct RasterVertex { float x=0,y=0,z=0,u=0,v=0;uint32_t color=0xffffffff; };
class RasterPipeline {
 uint32_t width_=0,height_=0;
 std::vector<uint32_t> color_;
 DepthSurface depth_;
 static float channel(uint32_t c,unsigned shift){return float((c>>shift)&255)/255.0f;}
 static uint32_t interpolateColor(uint32_t a,uint32_t b,uint32_t c,float wa,float wb,float wc){
  uint32_t out=0;for(unsigned sh:{0u,8u,16u,24u}){float q=channel(a,sh)*wa+channel(b,sh)*wb+channel(c,sh)*wc;out|=(uint32_t(std::clamp(q,0.0f,1.0f)*255.0f+0.5f)<<sh);}return out;
 }
 static float edge(float ax,float ay,float bx,float by,float px,float py){return (px-ax)*(by-ay)-(py-ay)*(bx-ax);}
public:
 RasterPipeline(uint32_t w,uint32_t h):width_(w),height_(h),depth_(w,h){
  if(w&&h&&uint64_t(w)*h<=16*1024*1024)color_.assign(size_t(w)*h,0xff000000);else width_=height_=0;
 }
 bool valid()const{return width_&&height_&&!color_.empty();}
 void clear(uint32_t rgba,float z=1.0f){std::fill(color_.begin(),color_.end(),rgba);depth_.clear(z);}
 size_t drawTriangle(const RasterVertex&a,const RasterVertex&b,const RasterVertex&c,
   const PixelState&state,const alliance::gpu::TextureUnit&textures,size_t textureId){
  if(!valid())return 0;
  const float area=edge(a.x,a.y,b.x,b.y,c.x,c.y);if(!std::isfinite(area)||std::abs(area)<1e-8f)return 0;
  float minxf=std::min({a.x,b.x,c.x}),maxxf=std::max({a.x,b.x,c.x});
  float minyf=std::min({a.y,b.y,c.y}),maxyf=std::max({a.y,b.y,c.y});
  if(!std::isfinite(minxf)||!std::isfinite(maxxf)||!std::isfinite(minyf)||!std::isfinite(maxyf))return 0;
  int minx=std::max(0,int(std::floor(std::max(-1.0f,minxf)))),maxx=std::min(int(width_)-1,int(std::ceil(std::min(float(width_),maxxf))));
  int miny=std::max(0,int(std::floor(std::max(-1.0f,minyf)))),maxy=std::min(int(height_)-1,int(std::ceil(std::min(float(height_),maxyf))));
  if(minx>maxx||miny>maxy)return 0;size_t written=0;
  for(int y=miny;y<=maxy;++y)for(int x=minx;x<=maxx;++x){
   float px=float(x)+0.5f,py=float(y)+0.5f;
   float wa=edge(b.x,b.y,c.x,c.y,px,py)/area,wb=edge(c.x,c.y,a.x,a.y,px,py)/area,wc=1.0f-wa-wb;
   if(wa<-1e-6f||wb<-1e-6f||wc<-1e-6f)continue;
   float z=wa*a.z+wb*b.z+wc*c.z;
   if(!depth_.testAndWrite(uint32_t(x),uint32_t(y),z,state.depthTest,false))continue;
   PixelInput in{};in.u=wa*a.u+wb*b.u+wc*c.u;in.v=wa*a.v+wb*b.v+wc*c.v;in.z=z;
   in.color=interpolateColor(a.color,b.color,c.color,wa,wb,wc);
   uint32_t shaded;if(!PixelStage::shade(in,state,textures,textureId,shaded))continue;
   size_t at=size_t(y)*width_+uint32_t(x);
   color_[at]=state.blend?alliance::gpu::TextureUnit::blendSrcOver(shaded,color_[at]):shaded;
   if(state.depthWrite)depth_.testAndWrite(uint32_t(x),uint32_t(y),z,false,true);
   ++written;
  }return written;
 }
 const uint32_t* framebuffer()const{return color_.data();}
 uint32_t width()const{return width_;}uint32_t height()const{return height_;}
};
}

enum { ID_MODE_BLADES=101, ID_MODE_NXE=102, ID_MODE_METRO=103, ID_ADD=104, ID_LAUNCH=105, ID_LIST=106, ID_REMOVE=107, ID_RUNTIME=108, ID_RUNTIME_EXTRACT=109, ID_SEARCH=110, ID_SORT=111, ID_REFRESH=112, ID_GUIDE=113 };
static HWND gList=nullptr,gStatus=nullptr,gDetails=nullptr,gSearch=nullptr,gSort=nullptr;
static HACCEL gAccelerators=nullptr;
static HBRUSH gPanelBrush=nullptr,gEditBrush=nullptr;
static std::wstring gMode=L"NXE";
static std::vector<std::wstring> gItems;
static std::vector<size_t> gVisibleItems;
static HFONT gFont=nullptr,gTitle=nullptr;
static const wchar_t* gCarouselNames[]={L"GAMES",L"SOCIAL",L"MUSIC",L"VIDEO",L"SYSTEM"};
static const wchar_t* gCarouselIcons[]={L"G",L"S",L"M",L"V",L"!"};
static int gCarouselIndex=0;
static double gCarouselPosition=0.0;
static bool gCarouselAnimating=false;
static DWORD gControllerIndex=DWORD(-1);
static WORD gPreviousControllerButtons=0;
static DWORD gControllerLastPoll=0;
static std::wstring SettingsPath(){wchar_t root[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,root);std::filesystem::path d=std::filesystem::path(root)/L"AllianceX360";std::filesystem::create_directories(d);return (d/L"standalone-dashboard.ini").wstring();}
static void Save(){auto f=SettingsPath();WritePrivateProfileStringW(L"Dashboard",L"Mode",gMode.c_str(),f.c_str());wchar_t n[16]{};wsprintfW(n,L"%u",(unsigned)gItems.size());WritePrivateProfileStringW(L"Library",L"Count",n,f.c_str());for(size_t i=0;i<gItems.size();++i){wchar_t k[32]{};wsprintfW(k,L"Item%u",(unsigned)i);WritePrivateProfileStringW(L"Library",k,gItems[i].c_str(),f.c_str());}}
static std::wstring Lower(std::wstring value){std::transform(value.begin(),value.end(),value.begin(),[](wchar_t c){return (wchar_t)towlower(c);});return value;}
static size_t SelectedItemIndex(){int n=(int)SendMessageW(gList,LB_GETCURSEL,0,0);return n>=0&&n<(int)gVisibleItems.size()?gVisibleItems[(size_t)n]:SIZE_MAX;}
static void Refresh(){
 if(!gList)return;
 std::wstring query;if(gSearch){int len=GetWindowTextLengthW(gSearch);std::vector<wchar_t>b((size_t)len+1);GetWindowTextW(gSearch,b.data(),len+1);query=Lower(b.data());}
 gVisibleItems.clear();
 for(size_t i=0;i<gItems.size();++i){std::wstring name=Lower(std::filesystem::path(gItems[i]).filename().wstring());if(query.empty()||name.find(query)!=std::wstring::npos)gVisibleItems.push_back(i);}
 int sort=gSort?(int)SendMessageW(gSort,CB_GETCURSEL,0,0):0;
 std::stable_sort(gVisibleItems.begin(),gVisibleItems.end(),[&](size_t a,size_t b){
  std::filesystem::path pa(gItems[a]),pb(gItems[b]);
  if(sort==1)return Lower(pa.extension().wstring())<Lower(pb.extension().wstring());
  if(sort==2)return Lower(pa.parent_path().wstring())<Lower(pb.parent_path().wstring());
  return Lower(pa.filename().wstring())<Lower(pb.filename().wstring());
 });
 SendMessageW(gList,LB_RESETCONTENT,0,0);
 for(size_t i:gVisibleItems){std::wstring name=std::filesystem::path(gItems[i]).filename().wstring();SendMessageW(gList,LB_ADDSTRING,0,(LPARAM)name.c_str());}
 if(gDetails){std::wstring summary=L"LIBRARY   "+std::to_wstring(gVisibleItems.size())+L" of "+std::to_wstring(gItems.size())+L" titles";SetWindowTextW(gDetails,summary.c_str());}
}
static void Load(){auto f=SettingsPath();wchar_t b[32768]{};GetPrivateProfileStringW(L"Dashboard",L"Mode",L"NXE",b,32768,f.c_str());gMode=b;if(gMode!=L"Blades"&&gMode!=L"NXE"&&gMode!=L"Metro")gMode=L"NXE";int count=GetPrivateProfileIntW(L"Library",L"Count",0,f.c_str());for(int i=0;i<count&&i<500;i++){wchar_t k[32]{};wsprintfW(k,L"Item%d",i);GetPrivateProfileStringW(L"Library",k,L"",b,32768,f.c_str());if(b[0]&&std::filesystem::is_regular_file(b)&&std::find(gItems.begin(),gItems.end(),b)==gItems.end())gItems.emplace_back(b);}Refresh();}
static void SetStatus(const wchar_t*s){if(gStatus)SetWindowTextW(gStatus,s);}
static void UpdateSelectionInfo(){
 if(!gDetails)return;
 size_t n=SelectedItemIndex();
 if(n==SIZE_MAX){SetWindowTextW(gDetails,L"GAME DETAILS   Select a title to see its file information.");return;}
 std::filesystem::path p(gItems[n]);
 std::wstring kind=p.extension()==L".xex"||p.extension()==L".XEX"?L"Xbox 360 XEX2 container":L"Windows application";
 std::wstring info=L"SELECTED   "+p.filename().wstring()+L"   ·   "+kind+L"   ·   "+p.parent_path().wstring();
 SetWindowTextW(gDetails,info.c_str());
}
static void LayoutDashboard(HWND h){
 RECT r{};GetClientRect(h,&r);int w=r.right-r.left,height=r.bottom-r.top;
 const int margin=24,gap=10,top=82;
 int usable=std::max(120,w-margin*2);
 int inspectW=std::clamp(usable/4,145,190);
 const int guideW=140;
 int modeW=std::max(90,(usable-inspectW-guideW-gap*4)/3);
 int x=margin;
 for(int id:{ID_MODE_BLADES,ID_MODE_NXE,ID_MODE_METRO}){HWND c=GetDlgItem(h,id);if(c){SetWindowPos(c,nullptr,x,top,modeW,42,SWP_NOZORDER);x+=modeW+gap;}}
 if(HWND c=GetDlgItem(h,ID_RUNTIME))SetWindowPos(c,nullptr,w-margin-inspectW,top,inspectW,42,SWP_NOZORDER);
 if(HWND c=GetDlgItem(h,ID_GUIDE))SetWindowPos(c,nullptr,w-margin-inspectW-150-gap,top,140,42,SWP_NOZORDER);
 if(gSearch)SetWindowPos(gSearch,nullptr,margin,378,std::max(180,usable-170),30,SWP_NOZORDER);
 if(gSort)SetWindowPos(gSort,nullptr,w-margin-160,378,160,30,SWP_NOZORDER);
 const int listTop=414;
 int listBottom=std::max(listTop+70,height-190);
 if(gList)SetWindowPos(gList,nullptr,margin,listTop,usable,listBottom-listTop,SWP_NOZORDER);
 if(gDetails)SetWindowPos(gDetails,nullptr,margin,height-178,usable,30,SWP_NOZORDER);
 int buttonY=height-128,bx=margin;
 int addW=std::max(130,usable/4),launchW=std::max(140,usable/4),removeW=std::max(100,usable/5);
 if(HWND c=GetDlgItem(h,ID_ADD)){SetWindowPos(c,nullptr,bx,buttonY,addW,42,SWP_NOZORDER);bx+=addW+gap;}
 if(HWND c=GetDlgItem(h,ID_LAUNCH)){SetWindowPos(c,nullptr,bx,buttonY,launchW,42,SWP_NOZORDER);bx+=launchW+gap;}
 if(HWND c=GetDlgItem(h,ID_REMOVE)){SetWindowPos(c,nullptr,bx,buttonY,removeW,42,SWP_NOZORDER);bx+=removeW+gap;}
 if(HWND c=GetDlgItem(h,ID_RUNTIME_EXTRACT))SetWindowPos(c,nullptr,bx,buttonY,std::max(80,w-margin-bx),42,SWP_NOZORDER);
 if(gStatus)SetWindowPos(gStatus,nullptr,margin,height-68,usable,30,SWP_NOZORDER);
}
static void BrowseAdd(){wchar_t p[32768]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=GetActiveWindow();o.lpstrFile=p;o.nMaxFile=32768;o.lpstrFilter=L"Dashboard items\0*.exe;*.xex\0Windows applications\0*.exe\0Xbox executable\0*.xex\0All files\0*.*\0\0";o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_EXPLORER;if(!GetOpenFileNameW(&o))return;
 std::wstring first=p;wchar_t*cur=p+first.size()+1;if(!*cur){if(std::find(gItems.begin(),gItems.end(),first)==gItems.end())gItems.push_back(first);}else{while(*cur){std::wstring full=first+L"\\"+cur;if(std::find(gItems.begin(),gItems.end(),full)==gItems.end())gItems.push_back(full);cur+=wcslen(cur)+1;}}
 Refresh();Save();SetStatus(L"Added to saved library. Select an item and press LAUNCH.");
}
// Defensive XEX2 metadata parser plus a deliberately limited PE extractor.
// Supported extraction: unencrypted XEX2 with no compression or Basic zero-fill
// compression. Retail AES and Normal/LZX compression are reported as unsupported.
namespace alliance::runtime {
struct XexMetadata{
 uint32_t moduleFlags=0,fileDataOffset=0,securityInfoOffset=0,entryPoint=0;
 uint32_t imageSize=0,loadAddress=0,imageFlags=0,pageDescriptorCount=0,pageSize=0,totalDescribedPages=0;
 bool pageCoverageMatches=false;
 std::array<uint32_t,4> pageCountsByType{};
 std::vector<XexPageDescriptor> pageDescriptors;
 uint32_t fileFormatInfoOffset=0,fileFormatInfoSize=0,encryptionType=0,compressionType=0;
 uint32_t titleId=0,normalWindowSize=0,normalFirstBlockSize=0;
 std::array<uint8_t,20> normalFirstBlockHash{};
 std::array<uint8_t,20> imageHash{};
 std::array<uint8_t,16> encryptedImageKey{};
 bool hasEncryptedImageKey=false;
 std::vector<XexBasicBlockInfo> basicBlocks;
 bool hasNormalCompressionInfo=false;
 bool hasEntryPoint=false,hasFileFormatInfo=false,hasExecutionInfo=false;
 std::vector<std::string> staticLibraries;
 std::string originalPeName;
 uint32_t optionalHeaders=0;uint64_t fileSize=0;
};
enum class XexLoadStatus:uint8_t{Ok,IoError,TooSmall,BadMagic,HeaderBounds,SecurityBounds,OptionalHeaderBounds,MissingEntryPoint,UnsupportedEncryption,UnsupportedCompression,UnsupportedLayout};
struct XexLoadResult{XexLoadStatus status=XexLoadStatus::IoError;XexMetadata metadata{};};
enum class XexExtractStatus:uint8_t{Success,InvalidXex,UnsupportedEncryption,UnsupportedCompression,MalformedBlocks,MalformedNormalBlocks,ImageTooLarge,IoError,InvalidPe};
struct XexExtractResult{XexExtractStatus status=XexExtractStatus::InvalidXex;std::vector<uint8_t> image;};
class XexLoader{
 static constexpr uint32_t MaxImageSize=256u*1024u*1024u;
 static uint32_t be32(const uint8_t*p){return(uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
 static bool readAt(std::ifstream&f,uint64_t offset,void*out,size_t n,uint64_t size){if(offset>size||n>size-offset)return false;f.clear();f.seekg(static_cast<std::streamoff>(offset));f.read(static_cast<char*>(out),static_cast<std::streamsize>(n));return f.gcount()==static_cast<std::streamsize>(n);}
 static bool validPe(const std::vector<uint8_t>&v){
  if(v.size()<0x40||v[0]!='M'||v[1]!='Z')return false;
  uint32_t pe=uint32_t(v[0x3c])|(uint32_t(v[0x3d])<<8)|(uint32_t(v[0x3e])<<16)|(uint32_t(v[0x3f])<<24);
  return pe<=v.size()&&v.size()-pe>=4&&v[pe]=='P'&&v[pe+1]=='E'&&v[pe+2]==0&&v[pe+3]==0;
 }
 static bool validImage(const XexMetadata&m,const std::vector<uint8_t>&image){
  // Integrity validation is mandatory: never treat a missing descriptor
  // table as an implicitly trusted image.
  if(image.size()!=m.imageSize||!validPe(image)||
     m.pageDescriptors.empty()||!m.pageCoverageMatches)
   return false;
  return VerifyXexPageDescriptorChain(
      image,m.pageDescriptors,m.imageHash,m.pageSize);
 }
public:
 XexLoadResult inspect(const std::filesystem::path&path)const{
  std::ifstream f(path,std::ios::binary);if(!f)return{XexLoadStatus::IoError,{}};
  f.seekg(0,std::ios::end);auto end=f.tellg();if(end<0x18)return{XexLoadStatus::TooSmall,{}};
  XexMetadata m{};m.fileSize=uint64_t(end);uint8_t h[0x18]{};
  if(!readAt(f,0,h,sizeof h,m.fileSize))return{XexLoadStatus::IoError,{}};
  if(std::memcmp(h,"XEX2",4)!=0)return{XexLoadStatus::BadMagic,{}};
  m.moduleFlags=be32(h+4);m.fileDataOffset=be32(h+8);m.securityInfoOffset=be32(h+16);m.optionalHeaders=be32(h+20);
  const uint64_t tableEnd=0x18ull+uint64_t(m.optionalHeaders)*8ull;
  if(m.optionalHeaders>4096||tableEnd>m.fileSize||!m.fileDataOffset||m.fileDataOffset>=m.fileSize)return{XexLoadStatus::HeaderBounds,m};
  if(!m.securityInfoOffset||uint64_t(m.securityInfoOffset)+0x184ull>m.fileSize)return{XexLoadStatus::SecurityBounds,m};
  uint8_t sec[0x184]{};if(!readAt(f,m.securityInfoOffset,sec,sizeof sec,m.fileSize))return{XexLoadStatus::SecurityBounds,m};
  const uint32_t secHeaderSize=be32(sec),secImageSize=be32(sec+4);
  m.imageSize=secImageSize;m.imageFlags=be32(sec+0x10c);m.loadAddress=be32(sec+0x110);std::copy(sec+0x114,sec+0x128,m.imageHash.begin());std::copy(sec+0x150,sec+0x160,m.encryptedImageKey.begin());m.hasEncryptedImageKey=true;m.pageDescriptorCount=be32(sec+0x180);
  // XEX2 image flag 0x10000000 selects 4 KiB pages; otherwise pages are 64 KiB.
  m.pageSize=(m.imageFlags&0x10000000u)?0x1000u:0x10000u;
  const uint64_t descriptorBytes=uint64_t(m.pageDescriptorCount)*0x18ull;
  if(secHeaderSize<0x184||secHeaderSize>m.fileSize-m.securityInfoOffset||descriptorBytes>secHeaderSize-0x184ull||m.pageDescriptorCount>65536)
   return{XexLoadStatus::SecurityBounds,m};
  if(!m.imageSize||uint64_t(m.loadAddress)+m.imageSize>0x100000000ull)return{XexLoadStatus::SecurityBounds,m};
  // Read the complete descriptor table. Page coverage is reported, not used
  // as a hard rejection until every XEX variant's padding rules are verified.
  std::vector<uint8_t> descriptorBytesRaw;
  try{descriptorBytesRaw.resize(static_cast<size_t>(descriptorBytes));}catch(...){return{XexLoadStatus::SecurityBounds,m};}
  if(descriptorBytes&&!readAt(f,uint64_t(m.securityInfoOffset)+0x184ull,
       descriptorBytesRaw.data(),descriptorBytesRaw.size(),m.fileSize))
   return{XexLoadStatus::SecurityBounds,m};
  if(!ParseXexPageDescriptors(descriptorBytesRaw,m.pageDescriptorCount,m.pageDescriptors,
       m.pageCountsByType,m.totalDescribedPages))
   return{XexLoadStatus::SecurityBounds,m};
  const uint64_t expectedPages=(uint64_t(m.imageSize)+m.pageSize-1)/m.pageSize;
  m.pageCoverageMatches=(m.totalDescribedPages==expectedPages);
  if(tableEnd>m.securityInfoOffset)return{XexLoadStatus::HeaderBounds,m};
  for(uint32_t i=0;i<m.optionalHeaders;++i){
   uint8_t pair[8];if(!readAt(f,0x18ull+uint64_t(i)*8,pair,8,m.fileSize))return{XexLoadStatus::IoError,m};
   uint32_t key=be32(pair),value=be32(pair+4),kind=key&0xffu;
   if(key==0x00010100u){m.entryPoint=value;m.hasEntryPoint=true;}
   if(key==0x00040006u){
    uint8_t info[0x18];
    if(!readAt(f,value,info,sizeof info,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
    m.titleId=be32(info+12);m.hasExecutionInfo=true;
   }
   if(key==0x000183ffu){
    uint8_t sizeBytes[4];
    if(!readAt(f,value,sizeBytes,4,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
    const uint32_t nameBytes=be32(sizeBytes);
    if(nameBytes<4||nameBytes>260||uint64_t(value)+nameBytes>m.fileSize)
     return{XexLoadStatus::OptionalHeaderBounds,m};
    std::vector<uint8_t> nameData(nameBytes-4);
    if(!nameData.empty()&&!readAt(f,uint64_t(value)+4,nameData.data(),nameData.size(),m.fileSize))
     return{XexLoadStatus::OptionalHeaderBounds,m};
    size_t nameLength=0;
    while(nameLength<nameData.size()&&nameData[nameLength])++nameLength;
    if(!nameLength)return{XexLoadStatus::OptionalHeaderBounds,m};
    m.originalPeName.assign(reinterpret_cast<const char*>(nameData.data()),nameLength);
   }
   if(key==0x000200ffu){
    uint8_t sizeBytes[4];
    if(!readAt(f,value,sizeBytes,4,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
    const uint32_t libraryBytes=be32(sizeBytes);
    if(libraryBytes<4||(libraryBytes-4)%16||uint64_t(value)+libraryBytes>m.fileSize||
       (libraryBytes-4)/16>256)return{XexLoadStatus::OptionalHeaderBounds,m};
    for(uint32_t n=0;n<(libraryBytes-4)/16;++n){
     uint8_t record[16];
     if(!readAt(f,uint64_t(value)+4ull+uint64_t(n)*16,record,sizeof record,m.fileSize))
      return{XexLoadStatus::OptionalHeaderBounds,m};
     size_t nameLength=0;while(nameLength<8&&record[nameLength])++nameLength;
     if(!nameLength)return{XexLoadStatus::OptionalHeaderBounds,m};
     m.staticLibraries.emplace_back(reinterpret_cast<const char*>(record),nameLength);
    }
   }
   if(key==0x000003ffu){
    m.fileFormatInfoOffset=value;m.hasFileFormatInfo=true;
    uint8_t info[8];if(!readAt(f,value,info,sizeof info,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
    m.fileFormatInfoSize=be32(info);
    if(m.fileFormatInfoSize<8||uint64_t(value)+m.fileFormatInfoSize>m.fileSize)return{XexLoadStatus::OptionalHeaderBounds,m};
    m.encryptionType=(uint32_t(info[4])<<8)|info[5];m.compressionType=(uint32_t(info[6])<<8)|info[7];
    if(m.compressionType==1){
     if(m.fileFormatInfoSize<16||(m.fileFormatInfoSize-8)%8)return{XexLoadStatus::OptionalHeaderBounds,m};
     const uint32_t count=(m.fileFormatInfoSize-8)/8;
     if(!count||count>65536)return{XexLoadStatus::OptionalHeaderBounds,m};
     uint64_t packed=0,expanded=0;
     try{m.basicBlocks.reserve(count);}catch(...){return{XexLoadStatus::OptionalHeaderBounds,m};}
     for(uint32_t n=0;n<count;++n){
      uint8_t pair[8];
      if(!readAt(f,uint64_t(value)+8ull+uint64_t(n)*8,pair,8,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
      XexBasicBlockInfo block{be32(pair),be32(pair+4)};
      packed+=block.dataSize;expanded+=uint64_t(block.dataSize)+block.zeroSize;
      if(packed>m.fileSize-m.fileDataOffset||expanded>m.imageSize)return{XexLoadStatus::OptionalHeaderBounds,m};
      m.basicBlocks.push_back(block);
     }
     if(expanded!=m.imageSize)return{XexLoadStatus::OptionalHeaderBounds,m};
    }
    if(m.compressionType==2){
     uint8_t normal[28];
     if(m.fileFormatInfoSize<36||!readAt(f,uint64_t(value)+8,normal,sizeof normal,m.fileSize))
      return{XexLoadStatus::OptionalHeaderBounds,m};
     m.normalWindowSize=be32(normal);
     m.normalFirstBlockSize=be32(normal+4);
     std::copy(normal+8,normal+28,m.normalFirstBlockHash.begin());
     if(m.normalWindowSize<0x8000||m.normalWindowSize>0x200000||
        (m.normalWindowSize&(m.normalWindowSize-1))!=0||
        !m.normalFirstBlockSize||m.normalFirstBlockSize>m.fileSize-m.fileDataOffset)
      return{XexLoadStatus::OptionalHeaderBounds,m};
     m.hasNormalCompressionInfo=true;
    }
   }else if(kind!=0&&kind!=1&&kind!=0xff){
    uint64_t bytes=uint64_t(kind)*4;if(uint64_t(value)+bytes>m.fileSize)return{XexLoadStatus::OptionalHeaderBounds,m};
   }else if(kind==0xff){
    uint8_t sizeBytes[4];if(!readAt(f,value,sizeBytes,4,m.fileSize))return{XexLoadStatus::OptionalHeaderBounds,m};
    uint32_t bytes=be32(sizeBytes);if(bytes<4||uint64_t(value)+bytes>m.fileSize)return{XexLoadStatus::OptionalHeaderBounds,m};
   }
  }
  if(!m.hasEntryPoint)return{XexLoadStatus::MissingEntryPoint,m};
  if(m.hasFileFormatInfo&&m.encryptionType>1)return{XexLoadStatus::UnsupportedEncryption,m};
  if(m.hasFileFormatInfo&&m.compressionType>2)return{XexLoadStatus::UnsupportedCompression,m};
  return{XexLoadStatus::UnsupportedLayout,m};
 }
 XexExtractResult extractBaseImage(const std::filesystem::path&path)const{
  auto parsed=inspect(path);if(parsed.status==XexLoadStatus::IoError)return{XexExtractStatus::IoError,{}};
  if(parsed.status!=XexLoadStatus::UnsupportedLayout)return{XexExtractStatus::InvalidXex,{}};
  const auto&m=parsed.metadata;
  if(!m.hasFileFormatInfo)return{XexExtractStatus::InvalidXex,{}};
  if(m.imageSize>MaxImageSize)return{XexExtractStatus::ImageTooLarge,{}};
  if(m.encryptionType!=0)return{XexExtractStatus::UnsupportedEncryption,{}};
  if(m.compressionType>2)return{XexExtractStatus::UnsupportedCompression,{}};
  std::ifstream f(path,std::ios::binary);if(!f)return{XexExtractStatus::IoError,{}};
  if(m.compressionType==2){
   if(!m.hasNormalCompressionInfo||m.normalWindowSize<0x8000||
      m.normalWindowSize>0x200000||m.fileSize<m.fileDataOffset)
    return{XexExtractStatus::MalformedNormalBlocks,{}};
   const uint64_t payloadSize=m.fileSize-m.fileDataOffset;
   if(payloadSize>MaxImageSize||payloadSize>SIZE_MAX)
    return{XexExtractStatus::ImageTooLarge,{}};
   std::vector<uint8_t> payload;
   try{payload.resize(static_cast<size_t>(payloadSize));}
   catch(...){return{XexExtractStatus::ImageTooLarge,{}};}
   if(!readAt(f,m.fileDataOffset,payload.data(),payload.size(),m.fileSize))
    return{XexExtractStatus::MalformedNormalBlocks,{}};
   uint32_t windowBits=0;for(uint32_t w=m.normalWindowSize;w>1;w>>=1)++windowBits;
   std::vector<uint8_t> lzxImage;
   if(!LoadXexNormalLzxImage(payload,m.normalFirstBlockSize,
       m.normalFirstBlockHash,windowBits,lzxImage,MaxImageSize,m.imageSize))
    return{XexExtractStatus::MalformedNormalBlocks,{}};
   if(!validImage(m,lzxImage))
    return{XexExtractStatus::InvalidPe,{}};
   return{XexExtractStatus::Success,std::move(lzxImage)};
  }
  std::vector<uint8_t> out;try{out.assign(m.imageSize,0);}catch(...){return{XexExtractStatus::ImageTooLarge,{}};}
  uint64_t input=m.fileDataOffset;size_t output=0;
  if(m.compressionType==0){
   if(!readAt(f,input,out.data(),out.size(),m.fileSize))return{XexExtractStatus::MalformedBlocks,{}};
  }else{
   // Basic compression metadata is an array of {compressed_size, zero_fill_size}.
   if(m.fileFormatInfoSize<16||(m.fileFormatInfoSize-8)%8)return{XexExtractStatus::MalformedBlocks,{}};
   const uint32_t blocks=(m.fileFormatInfoSize-8)/8;
   for(uint32_t i=0;i<blocks;++i){
    uint8_t pair[8];if(!readAt(f,uint64_t(m.fileFormatInfoOffset)+8ull+uint64_t(i)*8,pair,8,m.fileSize))return{XexExtractStatus::MalformedBlocks,{}};
    uint32_t dataSize=be32(pair),zeroSize=be32(pair+4);
    if(uint64_t(dataSize)+zeroSize>out.size()-output)return{XexExtractStatus::MalformedBlocks,{}};
    if(dataSize){if(!readAt(f,input,out.data()+output,dataSize,m.fileSize))return{XexExtractStatus::MalformedBlocks,{}};input+=dataSize;output+=dataSize;}
    output+=zeroSize; // output buffer was zero-initialized
   }
   if(output!=out.size())return{XexExtractStatus::MalformedBlocks,{}};
  }
  if(!validImage(m,out))return{XexExtractStatus::InvalidPe,{}};
  return{XexExtractStatus::Success,std::move(out)};
 }

 // Encrypted XEX path. The provider must implement the XEX container's
 // encryption/compression semantics and return a same-sized file copy. The
 // built-in provider uses CBC with an explicitly supplied image/session key;
 // it does not unwrap the per-file key using a console master key.
 XexExtractResult extractBaseImage(const std::filesystem::path&path,
                                   const XexDecryptProvider&provider)const{
  auto parsed=inspect(path);
  if(parsed.status==XexLoadStatus::IoError)return{XexExtractStatus::IoError,{}};
  if(parsed.status!=XexLoadStatus::UnsupportedLayout)return{XexExtractStatus::InvalidXex,{}};
  const auto&m=parsed.metadata;
  if(!m.hasFileFormatInfo)return{XexExtractStatus::InvalidXex,{}};
  if(m.encryptionType==0)return extractBaseImage(path);
  if(m.encryptionType!=1)return{XexExtractStatus::UnsupportedEncryption,{}};
  if(m.compressionType>2)return{XexExtractStatus::UnsupportedCompression,{}};
  if(m.imageSize>MaxImageSize||m.fileSize>SIZE_MAX)return{XexExtractStatus::ImageTooLarge,{}};

  std::vector<uint8_t> fileBytes;
  try{fileBytes.resize(static_cast<size_t>(m.fileSize));}
  catch(...){return{XexExtractStatus::ImageTooLarge,{}};}
  {
   std::ifstream f(path,std::ios::binary);
   if(!f||!readAt(f,0,fileBytes.data(),fileBytes.size(),m.fileSize))
    return{XexExtractStatus::IoError,{}};
  }
  XexEncryptionMetadata crypto{};
  crypto.encryptionType=m.encryptionType;
  crypto.compressionType=m.compressionType;
  crypto.encryptedRegionOffset=m.fileDataOffset;
  crypto.encryptedRegionSize=m.fileSize-m.fileDataOffset;
  crypto.basicBlocks=m.basicBlocks;
  crypto.regionBoundsValidated=crypto.encryptedRegionSize!=0&&
      crypto.encryptedRegionOffset<=fileBytes.size()&&
      crypto.encryptedRegionSize<=fileBytes.size()-crypto.encryptedRegionOffset;

  XexExtractResult extracted{XexExtractStatus::UnsupportedEncryption,{}};
  const auto pipeline=RunEncryptedXexPipeline(
      crypto,fileBytes,provider,[&](const std::vector<uint8_t>&decryptedFile){
       if(crypto.encryptedRegionOffset>decryptedFile.size()||
          crypto.encryptedRegionSize>decryptedFile.size()-crypto.encryptedRegionOffset)
        return false;
       const size_t payloadOffset=static_cast<size_t>(crypto.encryptedRegionOffset);
       const size_t payloadSize=static_cast<size_t>(crypto.encryptedRegionSize);
       if(m.compressionType==2){
        if(!m.hasNormalCompressionInfo||m.normalWindowSize<0x8000||
           m.normalWindowSize>0x200000||
           (m.normalWindowSize&(m.normalWindowSize-1))!=0||
           m.normalFirstBlockSize>payloadSize)return false;
        std::vector<uint8_t> payload(decryptedFile.begin()+payloadOffset,
                                     decryptedFile.begin()+payloadOffset+payloadSize);
        uint32_t windowBits=0;
        for(uint32_t w=m.normalWindowSize;w>1;w>>=1)++windowBits;
        if(!LoadXexNormalLzxImage(payload,m.normalFirstBlockSize,
             m.normalFirstBlockHash,windowBits,extracted.image,MaxImageSize,m.imageSize))
         return false;
       }else if(m.compressionType==0){
        if(m.imageSize>payloadSize)return false;
        extracted.image.assign(decryptedFile.begin()+payloadOffset,
                               decryptedFile.begin()+payloadOffset+m.imageSize);
       }else{
        if(m.fileFormatInfoSize<16||(m.fileFormatInfoSize-8)%8||
           uint64_t(m.fileFormatInfoOffset)+m.fileFormatInfoSize>decryptedFile.size())
         return false;
        extracted.image.assign(m.imageSize,0);
        size_t input=payloadOffset,output=0;
        const uint32_t blocks=(m.fileFormatInfoSize-8)/8;
        for(uint32_t i=0;i<blocks;++i){
         const size_t at=static_cast<size_t>(m.fileFormatInfoOffset)+8u+size_t(i)*8u;
         const uint32_t dataSize=be32(decryptedFile.data()+at);
         const uint32_t zeroSize=be32(decryptedFile.data()+at+4);
         if(uint64_t(dataSize)+zeroSize>extracted.image.size()-output||
            dataSize>decryptedFile.size()-input)return false;
         if(dataSize){
          std::copy_n(decryptedFile.data()+input,dataSize,extracted.image.data()+output);
          input+=dataSize;output+=dataSize;
         }
         output+=zeroSize;
        }
        if(output!=extracted.image.size())return false;
       }
       if(!validImage(m,extracted.image)){
        extracted.image.clear();return false;
       }
       return true;
      });
  if(pipeline==XexPipelineStatus::Success){
   extracted.status=XexExtractStatus::Success;
   return extracted;
  }
  extracted.image.clear();
  if(pipeline==XexPipelineStatus::ExtractionFailure)
   extracted.status=m.compressionType==2?XexExtractStatus::MalformedNormalBlocks:
                                         XexExtractStatus::InvalidPe;
  else extracted.status=XexExtractStatus::UnsupportedEncryption;
  return extracted;
 }
};
}

// XEX2 import-library directory parser and explicit Xbox export registry.
// The import table contains guest virtual addresses of PE import descriptors;
// descriptor contents are decoded only after the image is mapped.
namespace alliance::runtime {
struct XexImport {
 uint32_t recordAddress=0; // Guest virtual address of the import descriptor.
};
struct XexImportLibrary {
 std::string name;
 uint32_t id=0,version=0,minVersion=0;
 std::vector<XexImport> imports;
};
enum class ImportParseStatus:uint8_t{Success,NoImportTable,IoError,MalformedHeader,MalformedStrings,MalformedLibrary,LimitExceeded};
struct ImportParseResult {
 ImportParseStatus status=ImportParseStatus::NoImportTable;
 std::vector<XexImportLibrary> libraries;
};
class XexImportParser {
 static uint32_t be32(const uint8_t*p){return(uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
 static uint16_t be16(const uint8_t*p){return uint16_t((uint16_t(p[0])<<8)|p[1]);}
 static bool range(uint64_t total,uint64_t off,uint64_t len){return off<=total&&len<=total-off;}
 static bool readAt(std::ifstream&f,uint64_t off,void*out,size_t n,uint64_t total){
  if(!range(total,off,n))return false;f.clear();f.seekg(static_cast<std::streamoff>(off));
  f.read(static_cast<char*>(out),static_cast<std::streamsize>(n));return f.gcount()==static_cast<std::streamsize>(n);
 }
public:
 ImportParseResult parse(const std::filesystem::path&path)const{
  std::ifstream f(path,std::ios::binary);if(!f)return{ImportParseStatus::IoError,{}};
  f.seekg(0,std::ios::end);auto end=f.tellg();if(end<0x18)return{ImportParseStatus::MalformedHeader,{}};
  const uint64_t fileSize=uint64_t(end);uint8_t h[0x18];
  if(!readAt(f,0,h,sizeof h,fileSize)||std::memcmp(h,"XEX2",4))return{ImportParseStatus::MalformedHeader,{}};
  const uint32_t count=be32(h+20);if(count>4096||!range(fileSize,0x18,uint64_t(count)*8))return{ImportParseStatus::MalformedHeader,{}};
  uint32_t importOffset=0;
  for(uint32_t i=0;i<count;++i){
   uint8_t pair[8];if(!readAt(f,0x18ull+uint64_t(i)*8,pair,8,fileSize))return{ImportParseStatus::MalformedHeader,{}};
   if(be32(pair)==0x000103ffu){importOffset=be32(pair+4);break;}
  }
  if(!importOffset)return{ImportParseStatus::NoImportTable,{}};
  uint8_t head[12];if(!readAt(f,importOffset,head,sizeof head,fileSize))return{ImportParseStatus::MalformedHeader,{}};
  const uint32_t totalSize=be32(head),stringSize=be32(head+4),stringCount=be32(head+8);
  if(totalSize<12||totalSize>16u*1024u*1024u||!range(fileSize,importOffset,totalSize)||
     stringSize>totalSize-12||stringCount>256)
   return{ImportParseStatus::MalformedHeader,{}};
  const uint64_t stringDataOffset=uint64_t(importOffset)+12;
  const uint32_t stringBytes=stringSize;
  if(!range(totalSize,12,stringBytes))return{ImportParseStatus::MalformedStrings,{}};
  std::vector<std::string> strings;
  try{strings.reserve(stringCount);}catch(...){return{ImportParseStatus::LimitExceeded,{}};}
  uint32_t cursor=0;
  for(uint32_t i=0;i<stringCount;++i){
   if(cursor>=stringBytes)return{ImportParseStatus::MalformedStrings,{}};
   std::string value;bool terminated=false;
   while(cursor<stringBytes){
    uint8_t ch;if(!readAt(f,stringDataOffset+cursor,&ch,1,fileSize))return{ImportParseStatus::MalformedStrings,{}};
    ++cursor;if(!ch){terminated=true;break;}
    if(value.size()>=255)return{ImportParseStatus::MalformedStrings,{}};
    value.push_back(char(ch));
   }
   if(!terminated||value.empty())return{ImportParseStatus::MalformedStrings,{}};
   strings.push_back(std::move(value));
   cursor=(cursor+3u)&~3u;
  }
  uint64_t libraryCursor=12ull+stringSize;
  // The format places library records immediately after the string table.
  if(libraryCursor>totalSize)return{ImportParseStatus::MalformedLibrary,{}};
  ImportParseResult result;result.status=ImportParseStatus::Success;
  while(libraryCursor<totalSize){
   if(totalSize-libraryCursor<0x28)return{ImportParseStatus::MalformedLibrary,{}};
   uint8_t lib[0x28];if(!readAt(f,uint64_t(importOffset)+libraryCursor,lib,sizeof lib,fileSize))
    return{ImportParseStatus::MalformedLibrary,{}};
   const uint32_t libSize=be32(lib),id=be32(lib+0x18),version=be32(lib+0x1c),minVersion=be32(lib+0x20);
   const uint16_t nameIndex=uint16_t(be16(lib+0x24)&0xffu),imports=be16(lib+0x26);
   if(libSize<0x28||libSize>totalSize-libraryCursor||uint64_t(0x28)+uint64_t(imports)*4>libSize||
      nameIndex>=strings.size())return{ImportParseStatus::MalformedLibrary,{}};
   if(result.libraries.size()>=64)return{ImportParseStatus::LimitExceeded,{}};
   XexImportLibrary library;library.name=strings[nameIndex];library.id=id;library.version=version;library.minVersion=minVersion;
   try{library.imports.reserve(imports);}catch(...){return{ImportParseStatus::LimitExceeded,{}};}
   for(uint16_t j=0;j<imports;++j){
    uint8_t raw[4];uint64_t at=uint64_t(importOffset)+libraryCursor+0x28ull+uint64_t(j)*4;
    if(!readAt(f,at,raw,4,fileSize))return{ImportParseStatus::MalformedLibrary,{}};
    uint32_t recordAddress=be32(raw);
    if(!recordAddress)return{ImportParseStatus::MalformedLibrary,{}};
    library.imports.push_back({recordAddress});
   }
   result.libraries.push_back(std::move(library));libraryCursor+=libSize;
  }
  return result;
 }
};
struct XboxExport {
 std::string name;
 bool implemented=false;
 bool isVariable=false;
};
class XboxExportRegistry {
 std::unordered_map<std::string,std::unordered_map<uint16_t,XboxExport>> exports_;
 static std::string normalize(std::string name){
  for(char&c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
  if(name=="xboxkrnl")name="xboxkrnl.exe";
  if(name=="xam")name="xam.xex";
  return name;
 }
public:
 XboxExportRegistry(){
  for(const auto&e:kXboxkrnlExports)registerExport("xboxkrnl.exe",e.ordinal,e.name,false,e.isVariable);
  for(const auto&e:kXamExports)registerExport("xam.xex",e.ordinal,e.name,false,e.isVariable);
 }
 bool registerExport(const std::string&library,uint16_t ordinal,const std::string&name,bool implemented=false,bool isVariable=false){
  if(library.empty()||name.empty())return false;
  auto&table=exports_[normalize(library)];
  if(table.find(ordinal)!=table.end())return false;
  table.emplace(ordinal,XboxExport{name,implemented,isVariable});return true;
 }
 const XboxExport* resolve(const std::string&library,uint16_t ordinal)const{
  auto lib=exports_.find(normalize(library));if(lib==exports_.end())return nullptr;
  auto entry=lib->second.find(ordinal);return entry==lib->second.end()?nullptr:&entry->second;
 }
};

// XEX import-table entries are guest virtual addresses of import descriptors.
// Descriptor type 0 starts an import; type 1 supplies its PPC thunk address.
// Only validated function-thunk addresses are patched and dispatched.
enum class ImportResolveStatus:uint8_t{Success,NoImportTable,AddressNotMapped,MalformedRecord,LimitExceeded};
struct XexResolvedImport {uint16_t ordinal=0;uint32_t valueAddress=0,thunkAddress=0;bool isFunction=false;};
struct XexResolvedLibrary {std::string name;std::vector<XexResolvedImport> imports;};
struct ImportResolveResult {ImportResolveStatus status=ImportResolveStatus::NoImportTable;std::vector<XexResolvedLibrary> libraries;uint32_t failureAddress=0,failureValue=0,libraryIndex=0,entryIndex=0,previousRecordAddress=0,nextRecordAddress=0;std::string failureLibraryName;std::array<uint8_t,16> failureBytes{};bool hasFailureBytes=false;};
class XexImportResolver {
 static uint32_t be32(const uint8_t*p){return(uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
public:
 static uint32_t decodeBe32(const uint8_t*p){return be32(p);}

public:
 ImportResolveResult resolve(const ImportParseResult&parsed,const AddressSpace&memory)const{
  if(parsed.status==ImportParseStatus::NoImportTable)return{ImportResolveStatus::NoImportTable,{}};
  if(parsed.status!=ImportParseStatus::Success)return{ImportResolveStatus::MalformedRecord,{}};
  ImportResolveResult result;result.status=ImportResolveStatus::Success;
  try{
   result.libraries.reserve(parsed.libraries.size());
   for(size_t libraryIndex=0;libraryIndex<parsed.libraries.size();++libraryIndex){
    const auto&lib=parsed.libraries[libraryIndex];
    XexResolvedLibrary resolved;resolved.name=lib.name;
    for(size_t entryIndex=0;entryIndex<lib.imports.size();++entryIndex){
     const auto&entry=lib.imports[entryIndex];
     uint8_t raw[4];if(!memory.read(entry.recordAddress,raw,4)){ImportResolveResult failure;failure.status=ImportResolveStatus::AddressNotMapped;failure.failureAddress=entry.recordAddress;failure.libraryIndex=static_cast<uint32_t>(libraryIndex);failure.entryIndex=static_cast<uint32_t>(entryIndex);return failure;}
     uint32_t value=be32(raw);uint8_t type=uint8_t(value>>24);uint16_t ordinal=uint16_t(value&0xffffu);
     auto makeFailure=[&](ImportResolveStatus status){ImportResolveResult failure;failure.status=status;failure.failureAddress=entry.recordAddress;failure.failureValue=value;failure.libraryIndex=static_cast<uint32_t>(libraryIndex);failure.entryIndex=static_cast<uint32_t>(entryIndex);failure.failureLibraryName=lib.name;if(entryIndex>0)failure.previousRecordAddress=lib.imports[entryIndex-1].recordAddress;if(entryIndex+1<lib.imports.size())failure.nextRecordAddress=lib.imports[entryIndex+1].recordAddress;std::copy_n(raw,4,failure.failureBytes.data());failure.hasFailureBytes=true;if(entry.recordAddress<=UINT32_MAX-4u)memory.read(entry.recordAddress+4u,failure.failureBytes.data()+4,12);return failure;};
     if(type==0){
      if(resolved.imports.size()>=65536)return makeFailure(ImportResolveStatus::LimitExceeded);
      resolved.imports.push_back({ordinal,entry.recordAddress,0,false});
     }else if(type==1){
      if(resolved.imports.empty())return makeFailure(ImportResolveStatus::MalformedRecord);
      auto&prior=resolved.imports.back();
      if(prior.ordinal!=ordinal||prior.thunkAddress)return makeFailure(ImportResolveStatus::MalformedRecord);
      prior.thunkAddress=entry.recordAddress;prior.isFunction=true;
     }else return makeFailure(ImportResolveStatus::MalformedRecord);
    }
    result.libraries.push_back(std::move(resolved));
   }
  }catch(...){return{ImportResolveStatus::LimitExceeded,{}};}
  return result;
 }
};
enum class ImportLinkStatus:uint8_t{Linked,NoFunctionThunks,UnsupportedDataImports,InvalidImportRecords,AddressNotMapped,MemoryError};
struct ImportBinding {
 std::string library,name;
 uint16_t ordinal=0;
 uint32_t valueAddress=0,guestAddress=0;
 bool known=false;
};
class GuestImportLinker : public GuestImportDispatcher {
 using Handler=std::function<bool(alliance::kernel::PpcContext&,AddressSpace&)>;
 std::unordered_map<uint32_t,ImportBinding> bindings_;
 std::unordered_map<std::string,Handler> handlers_;
 std::unordered_map<uint32_t,std::array<uint8_t,4>> originalInstructions_;
 static std::string key(const std::string&library,uint16_t ordinal){
  std::string k=library;for(char&c:k)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
  if(k=="xboxkrnl")k="xboxkrnl.exe";if(k=="xam")k="xam.xex";
  k.push_back('#');k+=std::to_string(ordinal);return k;
 }
public:
 ImportLinkStatus link(const ImportResolveResult&imports,const XboxExportRegistry&exports,AddressSpace&memory){
  if(imports.status!=ImportResolveStatus::Success)return imports.status==ImportResolveStatus::NoImportTable?ImportLinkStatus::NoFunctionThunks:ImportLinkStatus::InvalidImportRecords;
  std::vector<ImportBinding> pending;
  try{
   for(const auto&lib:imports.libraries)for(const auto&imp:lib.imports){
    if(!imp.isFunction)return ImportLinkStatus::UnsupportedDataImports;
    if(!imp.thunkAddress||(imp.thunkAddress&3u)!=0u)return ImportLinkStatus::InvalidImportRecords;
    const auto*e=exports.resolve(lib.name,imp.ordinal);
    if(e&&e->isVariable)return ImportLinkStatus::InvalidImportRecords;
    if(!memory.contains(imp.thunkAddress,4))return ImportLinkStatus::AddressNotMapped;
    pending.push_back({lib.name,e?e->name:std::string(),imp.ordinal,imp.valueAddress,imp.thunkAddress,e!=nullptr});
   }
  }catch(...){return ImportLinkStatus::MemoryError;}
  if(pending.empty())return ImportLinkStatus::NoFunctionThunks;
  std::unordered_map<uint32_t,ImportBinding> nextBindings;
  std::unordered_map<uint32_t,std::array<uint8_t,4>> originals;
  std::vector<uint32_t> patched;
  try{
   patched.reserve(pending.size());
   bindings_.reserve(bindings_.size()+pending.size());
   originalInstructions_.reserve(originalInstructions_.size()+pending.size());
   for(const auto&b:pending){
    if(bindings_.count(b.guestAddress)||nextBindings.count(b.guestAddress))return ImportLinkStatus::InvalidImportRecords;
    std::array<uint8_t,4> old{};if(!memory.read(b.guestAddress,old.data(),old.size()))return ImportLinkStatus::AddressNotMapped;
    originals.emplace(b.guestAddress,old);nextBindings.emplace(b.guestAddress,b);
   }
  }catch(...){return ImportLinkStatus::MemoryError;}
  const uint8_t trap[4]={0x44,0x00,0x00,0x42}; // PPC 'sc 2' (XEX import-dispatch convention); intercepted before CPU decode.
  for(const auto&b:pending){
   if(!memory.write(b.guestAddress,trap,sizeof trap)){
    for(uint32_t address:patched){auto it=originals.find(address);if(it!=originals.end())memory.write(address,it->second.data(),it->second.size());}
    return ImportLinkStatus::MemoryError;
   }
   patched.push_back(b.guestAddress);
  }
  bindings_.merge(nextBindings);
  originalInstructions_.merge(originals);
  return ImportLinkStatus::Linked;
 }
 bool unlink(AddressSpace&memory){
  bool restored=true;
  for(const auto&entry:originalInstructions_)
   if(!memory.write(entry.first,entry.second.data(),entry.second.size()))restored=false;
  if(restored){bindings_.clear();originalInstructions_.clear();}
  return restored;
 }
 bool registerHandler(const std::string&library,uint16_t ordinal,Handler handler){
  if(library.empty()||!handler)return false;
  try{return handlers_.emplace(key(library,ordinal),std::move(handler)).second;}
  catch(...){return false;}
 }
 bool unregisterHandler(const std::string&library,uint16_t ordinal){
  if(library.empty())return false;
  return handlers_.erase(key(library,ordinal))!=0;
 }
 bool isImplemented(const std::string&library,uint16_t ordinal)const{
  if(library.empty())return false;
  return handlers_.find(key(library,ordinal))!=handlers_.end();
 }
 bool isThunkImplemented(uint32_t guestAddress)const{
  auto it=bindings_.find(guestAddress);
  return it!=bindings_.end()&&it->second.known&&isImplemented(it->second.library,it->second.ordinal);
 }
 bool hasHandler(const std::string&library,uint16_t ordinal)const{return handlers_.find(key(library,ordinal))!=handlers_.end();}
 const ImportBinding* find(uint32_t guestAddress)const{
  auto it=bindings_.find(guestAddress);return it==bindings_.end()?nullptr:&it->second;
 }
 ImportDispatchStatus dispatch(uint32_t guestAddress,alliance::kernel::PpcContext&context,AddressSpace&memory)const override{
  auto it=bindings_.find(guestAddress);if(it==bindings_.end())return ImportDispatchStatus::NotThunk;
  auto handler=handlers_.find(key(it->second.library,it->second.ordinal));
  if(handler==handlers_.end()||!it->second.known)return ImportDispatchStatus::NotImplemented;
  if(!handler->second(context,memory))return ImportDispatchStatus::NotImplemented;
  context.pc=context.lr;return ImportDispatchStatus::Handled;
 }
 size_t thunkCount()const{return bindings_.size();}
 size_t knownThunkCount()const{
  size_t count=0;for(const auto&entry:bindings_)if(entry.second.known)++count;return count;
 }
 size_t unknownOrdinalThunkCount()const{return thunkCount()-knownThunkCount();}
 size_t implementedThunkCount()const{
  size_t count=0;
  for(const auto&entry:bindings_){
   const auto&binding=entry.second;
   if(binding.known&&handlers_.find(key(binding.library,binding.ordinal))!=handlers_.end())++count;
  }
  return count;
 }
 size_t knownButUnimplementedThunkCount()const{return knownThunkCount()-implementedThunkCount();}
 size_t unimplementedThunkCount()const{return thunkCount()-implementedThunkCount();}
};

// First native Xbox kernel services. These handlers use the PPC ABI (r3 is
// the first argument/result) and guest big-endian memory; unsupported APIs
// remain unregistered and therefore fail closed in the import dispatcher.
static bool RegisterCoreXboxKernelHandlers(GuestImportLinker&linker,alliance::kernel::Scheduler&scheduler){
 const bool queryTime=linker.hasHandler("xboxkrnl.exe",0x0084)||linker.registerHandler("xboxkrnl.exe",0x0084,
  [](alliance::kernel::PpcContext&context,AddressSpace&memory){
   const uint32_t destination=static_cast<uint32_t>(context.gpr[3]);
   using namespace std::chrono;
   const auto now=system_clock::now().time_since_epoch();
   const uint64_t unix100ns=static_cast<uint64_t>(duration_cast<nanoseconds>(now).count()/100);
   constexpr uint64_t WindowsEpoch100ns=116444736000000000ull;
   const uint64_t ticks=WindowsEpoch100ns+unix100ns;
   const uint8_t bytes[8]={
    static_cast<uint8_t>(ticks>>56),static_cast<uint8_t>(ticks>>48),
    static_cast<uint8_t>(ticks>>40),static_cast<uint8_t>(ticks>>32),
    static_cast<uint8_t>(ticks>>24),static_cast<uint8_t>(ticks>>16),
    static_cast<uint8_t>(ticks>>8),static_cast<uint8_t>(ticks)};
   return destination!=0&&memory.write(destination,bytes,sizeof bytes);
  });
 const bool closeHandle=linker.hasHandler("xboxkrnl.exe",0x00cf)||linker.registerHandler("xboxkrnl.exe",0x00cf,
  [&scheduler](alliance::kernel::PpcContext&context,AddressSpace&){
   const uint32_t handle=static_cast<uint32_t>(context.gpr[3]);
   context.gpr[3]=scheduler.closeObject(handle)?0ull:0xC0000008ull; // STATUS_INVALID_HANDLE
   return true;
  });
 const bool allocatePool=linker.hasHandler("xboxkrnl.exe",0x0009)||linker.registerHandler("xboxkrnl.exe",0x0009,
  [](alliance::kernel::PpcContext&context,AddressSpace&memory){
   // ExAllocatePool(PoolType, NumberOfBytes): return a guest virtual address in r3.
   // PoolType variants currently share the same bounded zero-filled backing store.
   const size_t bytes=static_cast<uint32_t>(context.gpr[4]);
   context.gpr[3]=memory.allocateGuest(bytes);
   return true;
  });
 const bool freePool=linker.hasHandler("xboxkrnl.exe",0x000f)||linker.registerHandler("xboxkrnl.exe",0x000f,
  [](alliance::kernel::PpcContext&context,AddressSpace&memory){
   // ExFreePool(P) accepts only the exact base of a live pool allocation.
   const uint32_t address=static_cast<uint32_t>(context.gpr[3]);
   if(address&&!memory.freeGuest(address))return false;
   context.gpr[3]=0;
   return true;
  });
 return queryTime&&closeHandle&&allocatePool&&freePool;
}
static std::wstring FormatXexVersion(uint32_t v){
 return std::to_wstring((v>>28)&15)+L"."+std::to_wstring((v>>24)&15)+L"."+
        std::to_wstring((v>>8)&0xffff)+L"."+std::to_wstring(v&0xff);
}
}

// PE32 image mapping is implemented in pe_image_mapper.hpp.
// Bootstraps a guest thread only after an external/validated mapper has populated
// executable memory. This avoids treating encrypted/compressed XEX bytes as raw code.
namespace alliance::runtime {
enum class BootStatus:uint8_t{
 Started,InvalidXex,ExtractionFailed,UnsupportedEncryption,UnsupportedCompression,MalformedCompression,ExtractionIoError,ImageTooLarge,InvalidExtractedPe,MappingFailed,MappingInvalidImage,MappingUnsupportedMachine,MappingRelocationInvalid,MappingBoundsError,MappingMemoryError,EntryNotMapped,StackNotMapped,
 MalformedNormalCompression,ImportTableInvalid,ImportRecordsInvalid,ImportLinkFailed,ThreadCreationFailed
};
struct BootResult{
 BootStatus status=BootStatus::InvalidXex;
 uint32_t threadId=0,entryPoint=0,linkedThunks=0,imageBase=0,imageSize=0,stackBase=0;
 uint32_t importFailureAddress=0,importFailureValue=0,importFailureLibrary=0,importFailureEntry=0,importFailurePreviousAddress=0,importFailureNextAddress=0;std::string importFailureLibraryName;
 std::array<uint8_t,16> importFailureBytes{},importSourceBytes{};bool hasImportFailureBytes=false,hasImportSourceBytes=false;
};
class XexBootManager{
 XexLoader loader_;
 static constexpr uint32_t StackBase=0x7f000000u,StackSize=0x00100000u;
public:
 // Lower-level entry for callers that already mapped an image and stack.
 BootResult bootMapped(const std::filesystem::path&path,AddressSpace&memory,alliance::kernel::Scheduler&scheduler,uint32_t stackPointer,const XboxExportRegistry&exports,GuestImportLinker&linker,uint32_t priority=16,uint32_t mappedEntryPoint=0,const std::vector<uint8_t>*extractedSource=nullptr,uint32_t sourceLoadAddress=0)const{
  auto x=loader_.inspect(path);if(!x.metadata.hasEntryPoint)return{BootStatus::InvalidXex};
  if(!RegisterCoreXboxKernelHandlers(linker,scheduler))return{BootStatus::ImportLinkFailed};
  // When called by boot(), prefer the PE mapper's validated executable entry RVA.
  // The legacy mapped-image API keeps using the XEX metadata entry point.
  uint32_t entry=mappedEntryPoint?mappedEntryPoint:x.metadata.entryPoint;
  if((entry&3u)||!memory.contains(entry,4))return{BootStatus::EntryNotMapped,0,entry};
  uint32_t alignedStack=stackPointer&~15u;
  if(alignedStack<16||!memory.contains(alignedStack-16,16))return{BootStatus::StackNotMapped,0,entry};
  XexImportParser parser;auto parsed=parser.parse(path);
  uint32_t linked=0;
  if(parsed.status!=ImportParseStatus::NoImportTable){
   if(parsed.status!=ImportParseStatus::Success)return{BootStatus::ImportTableInvalid,0,entry};
   XexImportResolver resolver;auto resolved=resolver.resolve(parsed,memory);
   if(resolved.status!=ImportResolveStatus::Success){BootResult failure{BootStatus::ImportRecordsInvalid,0,entry};failure.importFailureAddress=resolved.failureAddress;failure.importFailureLibrary=resolved.libraryIndex;failure.importFailureEntry=resolved.entryIndex;failure.importFailureBytes=resolved.failureBytes;failure.hasImportFailureBytes=resolved.hasFailureBytes;failure.importFailureValue=resolved.hasFailureBytes?XexImportResolver::decodeBe32(resolved.failureBytes.data()):resolved.failureValue;failure.importFailurePreviousAddress=resolved.previousRecordAddress;failure.importFailureNextAddress=resolved.nextRecordAddress;failure.importFailureLibraryName=resolved.failureLibraryName;if(extractedSource&&resolved.failureAddress>=sourceLoadAddress){const uint64_t sourceRva=uint64_t(resolved.failureAddress)-sourceLoadAddress;if(sourceRva<extractedSource->size()){const size_t available=std::min(failure.importSourceBytes.size(),extractedSource->size()-static_cast<size_t>(sourceRva));std::copy_n(extractedSource->data()+static_cast<size_t>(sourceRva),available,failure.importSourceBytes.data());failure.hasImportSourceBytes=available==failure.importSourceBytes.size();}}return failure;}
   const size_t previousThunkCount=linker.thunkCount();
   auto linkStatus=linker.link(resolved,exports,memory);
   if(linkStatus!=ImportLinkStatus::Linked&&linkStatus!=ImportLinkStatus::NoFunctionThunks)
    return{BootStatus::ImportLinkFailed,0,entry};
   linked=uint32_t(linker.thunkCount()-previousThunkCount);
  }
  alliance::kernel::PpcContext c{};c.pc=entry;c.gpr[1]=alignedStack;
  uint32_t id=scheduler.create(priority,c);
  if(!id){if(linked)linker.unlink(memory);return{BootStatus::ThreadCreationFailed,0,entry};}
  return{BootStatus::Started,id,entry,linked};
 }

 // End-to-end supported XEX path: inspect -> extract -> map -> stack -> imports -> thread.
 // Supported extraction: uncompressed, Basic zero-fill, and Normal/LZX XEX2.
 // Encrypted payloads require an injected format-correct XEX decrypt provider;
 // PE32 HIGHLOW relocations are applied by the mapper, unknown types fail closed.
 BootResult boot(const std::filesystem::path&path,AddressSpace&memory,alliance::kernel::Scheduler&scheduler,
                 const XboxExportRegistry&exports,GuestImportLinker&linker,uint32_t priority=16,
                 const XexDecryptProvider&decrypt={})const{
  const auto inspected=loader_.inspect(path);
  // Inspect() uses UnsupportedLayout as its current "metadata parsed" sentinel;
  // every other status is a concrete parser/format failure and must survive to UI.
  if(inspected.status!=XexLoadStatus::UnsupportedLayout||!inspected.metadata.hasEntryPoint){
   switch(inspected.status){
    case XexLoadStatus::IoError:return{BootStatus::ExtractionIoError};
    case XexLoadStatus::UnsupportedEncryption:return{BootStatus::UnsupportedEncryption};
    case XexLoadStatus::UnsupportedCompression:return{BootStatus::UnsupportedCompression};
    case XexLoadStatus::MissingEntryPoint:return{BootStatus::InvalidXex};
    case XexLoadStatus::Ok:
    case XexLoadStatus::TooSmall:
    case XexLoadStatus::BadMagic:
    case XexLoadStatus::HeaderBounds:
    case XexLoadStatus::SecurityBounds:
    case XexLoadStatus::OptionalHeaderBounds:return{BootStatus::InvalidXex};
    case XexLoadStatus::UnsupportedLayout:break;
   }
   if(!inspected.metadata.hasEntryPoint)return{BootStatus::InvalidXex};
  }
  const auto extracted=loader_.extractBaseImage(path,decrypt);
  if(extracted.status!=XexExtractStatus::Success){
   // Preserve the extractor's concrete diagnosis all the way to the UI.
   switch(extracted.status){
    case XexExtractStatus::UnsupportedEncryption:return{BootStatus::UnsupportedEncryption};
    case XexExtractStatus::UnsupportedCompression:return{BootStatus::UnsupportedCompression};
    case XexExtractStatus::MalformedBlocks:return{BootStatus::MalformedCompression};
    case XexExtractStatus::MalformedNormalBlocks:return{BootStatus::MalformedNormalCompression};
    case XexExtractStatus::ImageTooLarge:return{BootStatus::ImageTooLarge};
    case XexExtractStatus::IoError:return{BootStatus::ExtractionIoError};
    case XexExtractStatus::InvalidPe:return{BootStatus::InvalidExtractedPe};
    case XexExtractStatus::InvalidXex:return{BootStatus::InvalidXex};
    case XexExtractStatus::Success:break;
   }
   return{BootStatus::ExtractionFailed};
  }
  PeImageMapper mapper;
  const auto mapped=mapper.map(extracted.image,inspected.metadata.loadAddress,memory);
  if(mapped.status!=PeMapStatus::Mapped){
   switch(mapped.status){
    case PeMapStatus::Mapped:break;
    case PeMapStatus::InvalidImage:return{BootStatus::MappingInvalidImage};
    case PeMapStatus::UnsupportedMachine:return{BootStatus::MappingUnsupportedMachine};
    case PeMapStatus::UnsupportedRebase:
    case PeMapStatus::RelocationInvalid:return{BootStatus::MappingRelocationInvalid};
    case PeMapStatus::BoundsError:return{BootStatus::MappingBoundsError};
    case PeMapStatus::MemoryError:return{BootStatus::MappingMemoryError};
   }
   return{BootStatus::MappingFailed};
  }
  if(!memory.reserve(StackBase,StackSize)){
   memory.release(mapped.base);
   return{BootStatus::StackNotMapped,0,mapped.entryPoint,0,mapped.base,mapped.size};
  }
  const uint32_t stackTop=StackBase+StackSize-16u;
  BootResult result=bootMapped(path,memory,scheduler,stackTop,exports,linker,priority,mapped.entryPoint,&extracted.image,inspected.metadata.loadAddress);
  if(result.status!=BootStatus::Started){
   memory.release(StackBase);
   memory.release(mapped.base);
   return result;
  }
  result.imageBase=mapped.base;
  result.imageSize=mapped.size;
  result.stackBase=StackBase;
  return result;
 }
};
}

// Retain guest address space, scheduler, linked imports, and boot metadata for
// the active title. This is the first lifecycle seam for a sustained guest loop;
// the current UI still performs only a bounded diagnostic run.
struct PersistentGuestSession {
 alliance::runtime::AddressSpace memory;
 alliance::kernel::Scheduler scheduler;
 alliance::runtime::XboxExportRegistry exports;
 alliance::runtime::GuestImportLinker linker;
 alliance::runtime::XexBootManager boot;
 alliance::runtime::BootResult result{};
 std::filesystem::path title;
 uint32_t threadId=0;
 uint64_t executedInstructions=0;
 bool executionStopped=false;
 std::wstring stopReason;
};
static std::unique_ptr<PersistentGuestSession> gGuestSession;
static DWORD gGuestStatusLastUpdate=0;
static void UpdateGuestRuntimeStatus(){
 if(!gGuestSession||!gStatus)return;
 const DWORD now=GetTickCount();
 if(gGuestStatusLastUpdate&&now-gGuestStatusLastUpdate<1000)return;
 gGuestStatusLastUpdate=now;
 auto&guest=*gGuestSession;
 const auto*thread=guest.scheduler.thread(guest.threadId);
 const uint32_t pc=thread?thread->context.pc:guest.result.entryPoint;
 wchar_t status[256]{};
 if(guest.executionStopped)
  std::swprintf(status,std::size(status),L"GUEST STOPPED · %llu PPC instructions · PC 0x%08X · %ls",static_cast<unsigned long long>(guest.executedInstructions),static_cast<unsigned>(pc),guest.stopReason.c_str());
 else
  std::swprintf(status,std::size(status),L"GUEST RUNNING · %llu PPC instructions · PC 0x%08X · timer quantum 500",static_cast<unsigned long long>(guest.executedInstructions),static_cast<unsigned>(pc));
 SetStatus(status);
}

// Keep guest CPU faults from terminating the dashboard's UI process.
// The SEH boundary is intentionally isolated in a function with no C++
// objects requiring stack unwinding (MSVC C2712 restriction).
static void ExecuteGuestQuantum(PersistentGuestSession* guest){
 if(!guest||guest->executionStopped)return;
 constexpr uint32_t GuestSliceBudget=500;
 alliance::runtime::ExecutionLoop loop(guest->scheduler,guest->memory,&guest->linker);
 const auto quantum=loop.runQuantum(GuestSliceBudget);
 guest->executedInstructions+=quantum.instructions;
 switch(quantum.stop){
  case alliance::runtime::ExecutionStop::QuantumComplete:
  case alliance::runtime::ExecutionStop::ThreadYielded:
  case alliance::runtime::ExecutionStop::ThreadBlocked:
  case alliance::runtime::ExecutionStop::ThreadSuspended: break;
  case alliance::runtime::ExecutionStop::NoRunnableThread:
   guest->stopReason=L"Guest scheduler has no runnable thread.";guest->executionStopped=true;break;
  case alliance::runtime::ExecutionStop::ThreadTerminated:
   guest->stopReason=L"Guest thread terminated.";guest->executionStopped=true;break;
  case alliance::runtime::ExecutionStop::MemoryFault:
  case alliance::runtime::ExecutionStop::UnsupportedInstruction:{
   const auto*faultThread=guest->scheduler.thread(quantum.threadId);
   const uint32_t faultPc=faultThread?faultThread->context.pc:guest->result.entryPoint;
   wchar_t detail[192]{};
   std::swprintf(detail,std::size(detail),L"Guest fault: stop=%ls, PC=0x%08X, instruction=0x%08X.",
    quantum.stop==alliance::runtime::ExecutionStop::MemoryFault?L"memory fault":L"unsupported PPC opcode",
    static_cast<unsigned>(faultPc),static_cast<unsigned>(quantum.faultInstruction));
   guest->stopReason=detail;guest->executionStopped=true;break;
  }
  case alliance::runtime::ExecutionStop::ImportNotImplemented:{
   const auto*faultThread=guest->scheduler.thread(quantum.threadId);
   const uint32_t faultPc=faultThread?faultThread->context.pc:guest->result.entryPoint;
   wchar_t detail[160]{};
   std::swprintf(detail,std::size(detail),L"Guest halted: unresolved import thunk at PC=0x%08X.",
    static_cast<unsigned>(faultPc));
   guest->stopReason=detail;guest->executionStopped=true;break;
  }
 }
}
static DWORD RunGuestQuantumGuarded(PersistentGuestSession* guest){
#if defined(_MSC_VER)
 __try { ExecuteGuestQuantum(guest); return 0; }
 __except(EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
#else
 try { ExecuteGuestQuantum(guest); return 0; }
 catch(...) { return 0xE06D7363u; }
#endif
}


static bool InspectXex(const std::filesystem::path& p,std::wstring& report){
 std::ifstream in(p,std::ios::binary);if(!in){report=L"Cannot open XEX file.";return false;}
 in.seekg(0,std::ios::end);const auto endPos=in.tellg();if(endPos<0x18){report=L"File is too small to contain an XEX2 header.";return false;}
 const uint64_t fileSize=(uint64_t)endPos;in.seekg(0);
 unsigned char h[0x18]{};in.read(reinterpret_cast<char*>(h),sizeof(h));
 if(in.gcount()!=sizeof(h)){report=L"Could not read complete XEX header.";return false;}
 if(h[0]!='X'||h[1]!='E'||h[2]!='X'||h[3]!='2'){report=L"Invalid or unsupported XEX magic (expected XEX2).";return false;}
 auto be32=[&](const unsigned char* b)->uint32_t{return (uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|uint32_t(b[3]);};
 const uint32_t moduleFlags=be32(h+4),fileDataOffset=be32(h+8),reserved=be32(h+12),securityInfoOffset=be32(h+16),optionalCount=be32(h+20);
 (void)moduleFlags;(void)reserved;
 if(optionalCount>4096){report=L"Rejected XEX: unreasonable optional-header count.";return false;}
 const uint64_t tableEnd=0x18ull+uint64_t(optionalCount)*8ull;
 if(tableEnd>fileSize){report=L"Rejected XEX: optional-header table extends past end of file.";return false;}
 if(fileDataOffset&&fileDataOffset>=fileSize){report=L"Rejected XEX: file-data offset is outside the file.";return false;}
 if(securityInfoOffset&&uint64_t(securityInfoOffset)+4>fileSize){report=L"Rejected XEX: security-info offset is outside the file.";return false;}
 report=L"XEX2 container inspection\n\nFile: "+p.filename().wstring()+L"\nFile size: "+std::to_wstring(fileSize)+L" bytes\nFile data offset: 0x";
 wchar_t hex[16]{};wsprintfW(hex,L"%08X",fileDataOffset);report+=hex;report+=L"\nSecurity-info offset: 0x";wsprintfW(hex,L"%08X",securityInfoOffset);report+=hex;
 report+=L"\nOptional-header entries: "+std::to_wstring(optionalCount)+L"\n\\nOptional-header keys:";
 if(fileSize>256ull*1024ull*1024ull){report=L"Rejected XEX: file exceeds 256 MiB inspection safety limit.";return false;}
 std::vector<uint8_t> fileBytes;
 try{fileBytes.resize(static_cast<size_t>(fileSize));}catch(...){report=L"Could not allocate bounded XEX inspection buffer.";return false;}
 in.clear();in.seekg(0);in.read(reinterpret_cast<char*>(fileBytes.data()),static_cast<std::streamsize>(fileBytes.size()));
 if(in.gcount()!=static_cast<std::streamsize>(fileBytes.size())){report=L"Could not read complete XEX file for structured header validation.";return false;}
 alliance::runtime::Xex2HeaderView parsedHeader;
 if(!alliance::runtime::ParseXex2Header(fileBytes,parsedHeader)){report=L"XEX2 fixed header or optional-header table failed structured validation.";return false;}
 for(const auto& item:parsedHeader.optionalHeaders){uint32_t key=item.key,value=item.value;report+=L"\n  0x";wsprintfW(hex,L"%08X",key);report+=hex;report+=L"  value 0x";wsprintfW(hex,L"%08X",value);report+=hex;}
 report+=L"\n\nXEX2 structural validation passed. This does not by itself prove the title is bootable: the runtime must still support its encryption/compression, PE mapping, relocations, imports and required kernel/XAM/XUI services.";
 return true;
}
static void AppendXexImportReport(const std::filesystem::path&path,std::wstring&report){
 alliance::runtime::XexImportParser parser;auto parsed=parser.parse(path);
 report+=L"\n\nXbox import libraries:\n";
 if(parsed.status==alliance::runtime::ImportParseStatus::NoImportTable){report+=L"No import-library table present.";return;}
 if(parsed.status!=alliance::runtime::ImportParseStatus::Success){report+=L"Import table rejected (malformed or unsupported structure).";return;}
 size_t total=0;
 for(const auto&lib:parsed.libraries){
  report+=std::wstring(lib.name.begin(),lib.name.end())+L" — "+std::to_wstring(lib.imports.size())+L" import records\n";
  report+=L"  Version: "+alliance::runtime::FormatXexVersion(lib.version)+L"  Min: "+alliance::runtime::FormatXexVersion(lib.minVersion)+L"\n";
  total+=lib.imports.size();
  for(const auto&entry:lib.imports){
   wchar_t line[80]{};wsprintfW(line,L"    descriptor address: 0x%08X\n",entry.recordAddress);report+=line;
  }
 }
 report+=L"Import records: "+std::to_wstring(total)+L"\n";
 report+=L"These are guest virtual addresses, not ordinal values. Ordinals and function-thunk addresses are decoded only after the PE image is mapped into guest memory.";
}
static void AppendXexMetadataReport(const std::filesystem::path&path,std::wstring&report){
 alliance::runtime::XexLoader loader;auto parsed=loader.inspect(path);
 auto hex32=[](uint32_t v){wchar_t b[16]{};wsprintfW(b,L"0x%08X",v);return std::wstring(b);};
 report+=L"\n\nDecoded XEX2 metadata:\n";
 if(parsed.status!=alliance::runtime::XexLoadStatus::UnsupportedLayout){
  report+=L"Metadata parser status: "+std::to_wstring(static_cast<unsigned>(parsed.status))+L" (not a fully supported load layout).";
  return;
 }
 const auto&m=parsed.metadata;
 report+=L"Entry point: "+(m.hasEntryPoint?hex32(m.entryPoint):L"not present")+L"\n";
 report+=L"Image load address: "+hex32(m.loadAddress)+L"\n";
 report+=L"Image size: "+std::to_wstring(m.imageSize)+L" bytes\n";
 report+=L"Security page descriptors: "+std::to_wstring(m.pageDescriptorCount)+L"\n";
 report+=L"Image page size: "+std::to_wstring(m.pageSize)+L" bytes\n";
 report+=L"Pages covered by descriptors: "+std::to_wstring(m.totalDescribedPages)+L"\n";
 report+=L"Page coverage: "+std::wstring(m.pageCoverageMatches?L"matches image size":L"differs from rounded image size; review required")+L"\n";
 report+=L"Page types (code/data/readonly/other): "+std::to_wstring(m.pageCountsByType[1])+L"/"+std::to_wstring(m.pageCountsByType[2])+L"/"+std::to_wstring(m.pageCountsByType[3])+L"/"+std::to_wstring(m.totalDescribedPages-m.pageCountsByType[1]-m.pageCountsByType[2]-m.pageCountsByType[3])+L"\n";
 if(m.hasExecutionInfo)report+=L"Title ID: "+hex32(m.titleId)+L"\n";
 if(!m.originalPeName.empty())report+=L"Original PE name: "+std::wstring(m.originalPeName.begin(),m.originalPeName.end())+L"\n";
 if(!m.staticLibraries.empty()){
  report+=L"Static libraries: "+std::to_wstring(m.staticLibraries.size())+L"\n";
  for(const auto&name:m.staticLibraries)report+=L"  "+std::wstring(name.begin(),name.end())+L"\n";
 }
 report+=L"File-format info offset: "+(m.hasFileFormatInfo?hex32(m.fileFormatInfoOffset):L"not present")+L"\n";
 if(m.hasFileFormatInfo){
  report+=L"Encryption type: "+std::to_wstring(m.encryptionType)+L"\n";
  report+=L"Compression type: "+std::to_wstring(m.compressionType)+L"\n";
  if(m.hasNormalCompressionInfo){
   report+=L"LZX window size: "+std::to_wstring(m.normalWindowSize)+L" bytes\n";
   report+=L"First compressed block: "+std::to_wstring(m.normalFirstBlockSize)+L" bytes\n";
  }
 }
 auto extraction=loader.extractBaseImage(path);
 const wchar_t*capability=L"not available";
 switch(extraction.status){
  case alliance::runtime::XexExtractStatus::Success:capability=L"PE image extracted and MZ/PE signatures validated";break;
  case alliance::runtime::XexExtractStatus::UnsupportedEncryption:capability=L"blocked: encryption is not supported";break;
  case alliance::runtime::XexExtractStatus::UnsupportedCompression:capability=L"blocked: compression mode is not supported";break;
  case alliance::runtime::XexExtractStatus::MalformedBlocks:capability=L"blocked: malformed Basic compression block table";break;
  case alliance::runtime::XexExtractStatus::MalformedNormalBlocks:capability=L"blocked: Normal/LZX block chain or decompression failed (check image key and decrypted stream)";break;
  case alliance::runtime::XexExtractStatus::ImageTooLarge:capability=L"blocked: image exceeds safety limit";break;
  case alliance::runtime::XexExtractStatus::InvalidPe:capability=L"blocked: extracted image is not a valid PE";break;
  case alliance::runtime::XexExtractStatus::IoError:capability=L"blocked: file I/O error";break;
  default:break;
 }
 report+=L"Current extraction capability: "+std::wstring(capability)+L"\n";
}
static std::wstring SaveXexInspectionReport(const std::filesystem::path& source,const std::wstring& report){
 std::error_code ec;
 const std::filesystem::path directory=L"AllianceX360-reports";
 std::filesystem::create_directories(directory,ec);
 if(ec)return L"";
 const std::filesystem::path destination=directory/(source.filename().wstring()+L".inspection.txt");
 if(report.size()>static_cast<size_t>(INT_MAX))return L"";
 const int required=WideCharToMultiByte(CP_UTF8,0,report.data(),static_cast<int>(report.size()),nullptr,0,nullptr,nullptr);
 if(required<=0)return L"";
 std::string utf8(static_cast<size_t>(required),'\\0');
 if(WideCharToMultiByte(CP_UTF8,0,report.data(),static_cast<int>(report.size()),utf8.data(),required,nullptr,nullptr)!=required)return L"";
 std::ofstream out(destination,std::ios::binary|std::ios::trunc);
 if(!out||!out.write(utf8.data(),static_cast<std::streamsize>(utf8.size())))return L"";
 return destination.wstring();
}

static void ExportXexPe(const std::filesystem::path& source){
 alliance::runtime::XexLoader loader;auto result=loader.extractBaseImage(source);
 if(result.status!=alliance::runtime::XexExtractStatus::Success){
  const wchar_t*message=L"Could not extract PE image. This build supports only unencrypted XEX2 with no compression or Basic zero-fill compression.";
  if(result.status==alliance::runtime::XexExtractStatus::UnsupportedEncryption)message=L"This XEX uses encryption. AES support is not implemented yet.";
  else if(result.status==alliance::runtime::XexExtractStatus::UnsupportedCompression)message=L"This XEX uses Normal/LZX or another unsupported compression mode.";
  else if(result.status==alliance::runtime::XexExtractStatus::InvalidPe)message=L"Extracted data did not pass PE signature validation.";
  else if(result.status==alliance::runtime::XexExtractStatus::MalformedBlocks)message=L"XEX Basic compression block table is malformed or truncated.";
  else if(result.status==alliance::runtime::XexExtractStatus::MalformedNormalBlocks)message=L"XEX Normal/LZX block chain or decompression failed. The decrypted stream or image key may be incorrect.";
  else if(result.status==alliance::runtime::XexExtractStatus::ImageTooLarge)message=L"XEX image exceeds the 256 MiB safety limit.";
  MessageBoxW(GetActiveWindow(),message,L"XEX extraction unavailable",MB_ICONWARNING);return;
 }
 std::wstring suggested=source.stem().wstring()+L".exe";wchar_t path[32768]{};wcsncpy_s(path,suggested.c_str(),_TRUNCATE);
 OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=GetActiveWindow();dialog.lpstrFile=path;dialog.nMaxFile=32768;
 dialog.lpstrFilter=L"PE executable image (*.exe)\0*.exe\0All files\0*.*\0\0";dialog.lpstrDefExt=L"exe";
 dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST;
 if(!GetSaveFileNameW(&dialog))return;
 std::ofstream out(path,std::ios::binary|std::ios::trunc);
 if(!out||!out.write(reinterpret_cast<const char*>(result.image.data()),static_cast<std::streamsize>(result.image.size()))){
  MessageBoxW(GetActiveWindow(),L"Failed to write the extracted PE image.",L"XEX extraction failed",MB_ICONERROR);return;
 }
 SetStatus(L"PE image extracted. This does not mean the Xbox game can run in Windows.");
 MessageBoxW(GetActiveWindow(),L"PE image extracted and signature-checked. Xbox imports, relocations, PPC execution and console services are still required to run the game.",L"XEX PE extraction complete",MB_ICONINFORMATION);
}

static void Mode(const wchar_t*m);
static void ShowGuideQuickMenu(HWND owner){
 HMENU menu=CreatePopupMenu();if(!menu){SetStatus(L"Guide menu unavailable: Win32 menu allocation failed.");return;}
 AppendMenuW(menu,MF_STRING,201,L"My Games / Library");
 AppendMenuW(menu,MF_STRING,202,L"Refresh game list");
 AppendMenuW(menu,MF_STRING,203,L"Controller status");
 AppendMenuW(menu,MF_STRING,204,L"Runtime capabilities");
 AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
 AppendMenuW(menu,MF_STRING,205,L"Dashboard: NXE");
 AppendMenuW(menu,MF_STRING,206,L"Dashboard: Blades");
 AppendMenuW(menu,MF_STRING,207,L"Dashboard: Metro");
 AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
 AppendMenuW(menu,MF_STRING,208,L"Close Guide");
 RECT rc{};GetClientRect(owner,&rc);POINT pt{rc.right/2,rc.top+110};ClientToScreen(owner,&pt);SetForegroundWindow(owner);
 UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_LEFTBUTTON|TPM_NONOTIFY,pt.x,pt.y,0,owner,nullptr);DestroyMenu(menu);
 switch(choice){
  case 201:SetFocus(gList);SetStatus(L"Guide: game library focused.");break;
  case 202:Refresh();UpdateSelectionInfo();SetStatus(L"Guide: library refreshed.");break;
  case 203:SetStatus(gControllerIndex==DWORD(-1)?L"Controller status: no XInput pad detected.":L"Controller status: XInput pad connected; Guide system button uses GameInput when available.");break;
  case 204:SetStatus(L"Runtime: dashboard shell, XEX inspection and limited PE extraction; retail Xbox boot/game compatibility is not implemented.");break;
  case 205:Mode(L"NXE");break;
  case 206:Mode(L"Blades");break;
  case 207:Mode(L"Metro");break;
  default:SetStatus(L"Guide menu closed.");break;
 }
}
#if defined(ALLIANCE_HAS_GAMEINPUT)
static AllianceGameInput* gGameInput=nullptr;
static GameInput::v4::GameInputSystemButtons gPreviousSystemButtons=GameInput::v4::GameInputSystemButtonNone;
static bool InitializeGuideInput(){return SUCCEEDED(GameInput::v4::GameInputCreate(&gGameInput));}
static void PollGuideButton(HWND owner){
 if(!gGameInput)return;
 AllianceGameInputReading* reading=nullptr;
 if(FAILED(gGameInput->GetCurrentReading(GameInput::v4::GameInputKindSystemButton,nullptr,&reading))||!reading)return;
 GameInput::v4::GameInputSystemButtons buttons=GameInput::v4::GameInputSystemButtonNone;
 if(reading->GetSystemButtonState(&buttons)){
  const bool guide=(buttons&GameInput::v4::GameInputSystemButtonGuide)!=0;
  const bool wasGuide=(gPreviousSystemButtons&GameInput::v4::GameInputSystemButtonGuide)!=0;
  gPreviousSystemButtons=buttons;
  if(guide&&!wasGuide)ShowGuideQuickMenu(owner);
 }
 reading->Release();
}
#else
static bool InitializeGuideInput(){return false;}
static void PollGuideButton(HWND){ }
#endif

static void Launch(){
 try {
 size_t n=SelectedItemIndex();
 if(n==SIZE_MAX){SetStatus(L"Select a title in the library first.");return;}
 std::filesystem::path path=gItems[n];
 if(!std::filesystem::is_regular_file(path)){SetStatus(L"Selected file no longer exists.");return;}
 auto ext=path.extension();
 if(ext!=L".xex"&&ext!=L".XEX"){
  HINSTANCE r=ShellExecuteW(GetActiveWindow(),L"open",path.c_str(),nullptr,path.parent_path().c_str(),SW_SHOWNORMAL);
  if((INT_PTR)r<=32){SetStatus(L"Windows failed to start this application.");return;}
  SetStatus(L"Launch request sent to Windows.");return;
 }
 // Start a retained guest session. A new launch replaces the previous title;
 // memory and scheduler survive the diagnostic dialog and subsequent UI events.
 gGuestSession=std::make_unique<PersistentGuestSession>();
 gGuestStatusLastUpdate=0;
 gGuestSession->title=path;
 auto& session=*gGuestSession;
 // Inspect security info before boot so an explicitly selected XEX2 Devkit
 // image can unwrap its per-image key without a manually supplied session key.
 alliance::runtime::XexLoader diagnosticLoader;
 const auto container=diagnosticLoader.inspect(path);
 char imageKeyHex[33]{};
 const DWORD keyLength=GetEnvironmentVariableA("ALLIANCE_XEX_IMAGE_KEY",imageKeyHex,
                                               static_cast<DWORD>(sizeof(imageKeyHex)));
 alliance::crypto::XexImageKey imageKey;
 auto keyStatus=keyLength==32
     ? alliance::crypto::ParseXexImageKeySetting(std::string_view(imageKeyHex,32),imageKey)
     : (keyLength!=0?alliance::crypto::XexImageKeyParseStatus::InvalidFormat
                    :alliance::crypto::XexImageKeyParseStatus::NotConfigured);
 SecureZeroMemory(imageKeyHex,sizeof(imageKeyHex));
 bool attemptedDevkitUnwrap=false;
 bool usedDevkitUnwrap=false;
 if(keyStatus==alliance::crypto::XexImageKeyParseStatus::NotConfigured &&
    container.metadata.hasEncryptedImageKey && container.metadata.encryptionType==1) {
  attemptedDevkitUnwrap=true;
  usedDevkitUnwrap=alliance::runtime::UnwrapXex2DevkitImageKey(
      container.metadata.encryptedImageKey,imageKey);
  if(usedDevkitUnwrap)keyStatus=alliance::crypto::XexImageKeyParseStatus::Ready;
 }
 const bool hasImageKey=keyStatus==alliance::crypto::XexImageKeyParseStatus::Ready;
 alliance::runtime::XexDecryptProvider decryptProvider;
 if(hasImageKey)decryptProvider=alliance::runtime::MakeXexAesCbcProvider(imageKey);
 std::wstring report=L"AllianceX360 guest launch diagnostic\n\nFile: "+path.filename().wstring()+L"\n";
 if(usedDevkitUnwrap)report+=L"XEX image key: Devkit-wrapped per-image key candidate successfully unwrapped; key is not trusted until extraction and integrity checks pass.\n";
 else if(keyStatus==alliance::crypto::XexImageKeyParseStatus::Ready)report+=L"XEX image key: external key supplied (value hidden)\n";
 else if(keyStatus==alliance::crypto::XexImageKeyParseStatus::InvalidFormat)report+=L"XEX image key: configured value is invalid; expected exactly 32 hexadecimal characters\n";
 else if(attemptedDevkitUnwrap)report+=L"XEX2 Devkit ImageKey unwrap failed; encrypted payload will fail closed\n";
 else report+=L"XEX image key: no applicable key material is configured; encrypted titles will fail closed\n";
 // Diagnostic preflight runs the real extraction and SHA-1 integrity path.
 // Boot repeats extraction independently; this report is not a substitute for it.
 const auto integrityCheck=diagnosticLoader.extractBaseImage(path,decryptProvider);
 switch(integrityCheck.status){
  case alliance::runtime::XexExtractStatus::Success:
   report+=L"Integrity validation: PASS — PE signatures, image size and XEX page-descriptor SHA-1 chain verified.\\n";break;
  case alliance::runtime::XexExtractStatus::InvalidPe:
   report+=L"Integrity validation: FAIL — PE/image or page-descriptor SHA-1 chain did not validate.\\n";break;
  case alliance::runtime::XexExtractStatus::MalformedNormalBlocks:
   report+=L"Integrity validation: FAIL/PENDING — Normal block hash chain or LZX decode failed; decrypted stream/key may be incorrect.\\n";break;
  case alliance::runtime::XexExtractStatus::UnsupportedEncryption:
   report+=L"Integrity validation: NOT RUN — encryption provider/key unavailable or rejected.\\n";break;
  case alliance::runtime::XexExtractStatus::UnsupportedCompression:
   report+=L"Integrity validation: NOT RUN — compression mode unsupported.\\n";break;
  case alliance::runtime::XexExtractStatus::MalformedBlocks:
   report+=L"Integrity validation: FAIL — Basic compression layout is malformed.\\n";break;
  case alliance::runtime::XexExtractStatus::ImageTooLarge:
   report+=L"Integrity validation: NOT RUN — image exceeds safety limit.\\n";break;
  case alliance::runtime::XexExtractStatus::IoError:
   report+=L"Integrity validation: NOT RUN — file I/O failed.\\n";break;
  default:
   report+=L"Integrity validation: NOT RUN — XEX metadata/extraction rejected.\\n";break;
 }
 if(integrityCheck.status!=alliance::runtime::XexExtractStatus::Success){
  report+=L"Trust state: REJECTED — candidate image key is not trusted; boot was blocked before guest mapping/execution.\\n";
  const auto saved=SaveXexInspectionReport(path,report);
  report+=saved.empty()?L"\\nReport save failed.":L"\\nSaved report: "+saved;
  MessageBoxW(GetActiveWindow(),report.c_str(),L"AllianceX360 — integrity gate",MB_ICONERROR);
  SetStatus(L"Launch blocked: XEX extraction/integrity verification did not pass.");
  gGuestSession.reset();
  return;
 }
 report+=L"Trust state: TRUSTED for this extracted image only — extraction and integrity verification passed.\\n";
 auto result=session.boot.boot(path,session.memory,session.scheduler,session.exports,
                               session.linker,16,decryptProvider);
 session.result=result;
 session.threadId=result.threadId;
 auto statusName=[](alliance::runtime::BootStatus s)->const wchar_t*{
  using S=alliance::runtime::BootStatus;
  switch(s){case S::Started:return L"Started (guest thread created)";case S::InvalidXex:return L"Invalid/unsupported XEX metadata";case S::ExtractionFailed:return L"XEX extraction failed (unspecified extractor error)";case S::UnsupportedEncryption:return L"XEX encryption could not be processed (missing key/provider or unsupported layout)";case S::UnsupportedCompression:return L"XEX Normal/LZX compression is unsupported";case S::MalformedCompression:return L"XEX Basic compression block table is malformed";case S::MalformedNormalCompression:return L"XEX Normal/LZX block chain validation or decompression failed (possible incorrect image key or decrypted stream)";case S::ExtractionIoError:return L"File I/O failed while extracting XEX";case S::ImageTooLarge:return L"XEX image exceeds the 256 MiB safety limit";case S::InvalidExtractedPe:return L"Extracted payload does not contain a valid PE image";case S::MappingFailed:return L"PE image mapping failed";case S::MappingInvalidImage:return L"Mapped PE layout is invalid";case S::MappingUnsupportedMachine:return L"PE machine is not supported (expected Xbox PPC)";case S::MappingRelocationInvalid:return L"PE relocation directory or relocation type is unsupported/malformed";case S::MappingBoundsError:return L"PE section/relocation exceeds validated image bounds";case S::MappingMemoryError:return L"Guest address-space allocation/write failed";case S::EntryNotMapped:return L"Entry point is not mapped/executable";case S::StackNotMapped:return L"Guest stack could not be mapped";case S::ImportTableInvalid:return L"Import table structure is invalid";case S::ImportRecordsInvalid:return L"Import records could not be resolved";case S::ImportLinkFailed:return L"Import thunk linking failed";case S::ThreadCreationFailed:return L"Guest thread creation failed";}return L"Unknown boot status";
 };
 report+=L"Boot pipeline: "+std::wstring(statusName(result.status))+L"\n";
 if(result.status==alliance::runtime::BootStatus::ImportRecordsInvalid){uint32_t rawFromBytes=result.hasImportFailureBytes?((uint32_t(result.importFailureBytes[0])<<24)|(uint32_t(result.importFailureBytes[1])<<16)|(uint32_t(result.importFailureBytes[2])<<8)|uint32_t(result.importFailureBytes[3])):result.importFailureValue;wchar_t detail[384]{};std::swprintf(detail,std::size(detail),L"Import resolver: lib=%u (%hs), record=%u, VA=0x%08X RVA=0x%08X raw(BE)=0x%08X\nNeighbor import pointers: prev=0x%08X next=0x%08X\n",result.importFailureLibrary,result.importFailureLibraryName.c_str(),result.importFailureEntry,result.importFailureAddress,result.importFailureAddress-container.metadata.loadAddress,rawFromBytes,result.importFailurePreviousAddress,result.importFailureNextAddress);report+=detail;if(result.hasImportFailureBytes){wchar_t bytesLine[160]{};std::swprintf(bytesLine,std::size(bytesLine),L"Mapped bytes @ failure: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\n",result.importFailureBytes[0],result.importFailureBytes[1],result.importFailureBytes[2],result.importFailureBytes[3],result.importFailureBytes[4],result.importFailureBytes[5],result.importFailureBytes[6],result.importFailureBytes[7],result.importFailureBytes[8],result.importFailureBytes[9],result.importFailureBytes[10],result.importFailureBytes[11],result.importFailureBytes[12],result.importFailureBytes[13],result.importFailureBytes[14],result.importFailureBytes[15]);report+=bytesLine;}if(result.hasImportSourceBytes){wchar_t sourceLine[192]{};std::swprintf(sourceLine,std::size(sourceLine),L"Extracted PE bytes @ same RVA: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\n",result.importSourceBytes[0],result.importSourceBytes[1],result.importSourceBytes[2],result.importSourceBytes[3],result.importSourceBytes[4],result.importSourceBytes[5],result.importSourceBytes[6],result.importSourceBytes[7],result.importSourceBytes[8],result.importSourceBytes[9],result.importSourceBytes[10],result.importSourceBytes[11],result.importSourceBytes[12],result.importSourceBytes[13],result.importSourceBytes[14],result.importSourceBytes[15]);report+=sourceLine;}report+=L"The resolver stopped at the first unreadable or malformed import descriptor; no guest code was executed.\n";}
 // Surface the exact container flags and key-source diagnostics.
 if(container.metadata.hasFileFormatInfo){
  wchar_t formatLine[192]{};
  wsprintfW(formatLine,L"XEX format: encryption=%u, compression=%u, imageSize=%u, loadAddress=0x%08X\\n",
    container.metadata.encryptionType,container.metadata.compressionType,
    container.metadata.imageSize,container.metadata.loadAddress);
  report+=formatLine;
  if(container.metadata.encryptionType!=0){
   report+=hasImageKey?L"Encrypted payload: external image key provider enabled; CBC decrypt and page-hash validation attempted.\\n":L"Encrypted payload: set ALLIANCE_XEX_IMAGE_KEY to a 32-character hex image/session key to enable decryption.\\n";
   report+=L"The environment value must be the already-unwrapped per-image key; console master-key unwrapping is intentionally not embedded.\\n";
   report+=L"Safety: no key guessing, console-key derivation, or treating ciphertext as a PE image is attempted.\\n";
  }
 }
 if(result.status==alliance::runtime::BootStatus::Started){
  wchar_t line[192]{};
  wsprintfW(line,L"Entry point: 0x%08X\nGuest image: 0x%08X (%u bytes)\nImport thunks linked: %u\n",
    result.entryPoint,result.imageBase,result.imageSize,result.linkedThunks);
  report+=line;
  auto*thread=session.scheduler.thread(result.threadId);
  if(thread){
   // Do not execute a separate diagnostic loop here. The retained scheduler
   // owns the initial context and the WM_TIMER quantum loop is the sole runner.
   thread->state=alliance::kernel::ThreadState::Ready;
   session.executionStopped=false;
   session.executedInstructions=0;
   report+=L"Entry point was installed in the new PPC thread context.\n";
   report+=L"Execution hand-off: scheduler-driven 500-instruction slices on the dashboard timer.\n";
  }else{
   session.executionStopped=true;
   session.stopReason=L"Boot succeeded but the scheduler thread context is missing.";
   report+=session.stopReason+L"\n";
  }
  report+=L"Compatibility remains partial: unsupported PPC instructions/imports and absent Xbox kernel/GPU/audio services can stop execution.";
 }else{
  session.executionStopped=true;
  report+=L"\nThe pipeline stopped before guest CPU execution. This status narrows the blocker; it does not imply the XEX is corrupt.";
 }
 MessageBoxW(GetActiveWindow(),report.c_str(),L"AllianceX360 guest launch diagnostic",MB_ICONINFORMATION);
 SetStatus(result.status==alliance::runtime::BootStatus::Started?L"Guest boot smoke-test completed; see diagnostic for stop reason.":L"Guest launch blocked during boot; diagnostic explains the stage.");
 } catch (...) {
  OutputDebugStringW(L"AllianceX360: C++ exception escaped the XEX launch pipeline.\\n");
  SetStatus(L"LAUNCH FAILED · exception caught; dashboard is still running.");
  MessageBoxW(GetActiveWindow(),L"An exception occurred while starting this XEX. The dashboard was kept open. Check the launch diagnostics.",L"AllianceX360 launch error",MB_ICONERROR);
 }
}
static void Mode(const wchar_t*m){
 if(!m)return;
 gMode=m;
 // Keep the five-tile carousel's focus valid and refresh every dashboard surface.
 gCarouselIndex=0;gCarouselPosition=0.0;gCarouselAnimating=false;
 if(HWND h=GetActiveWindow()){KillTimer(h,1);InvalidateRect(h,nullptr,TRUE);}
 Save();
 std::wstring status=L"Dashboard mode: "+gMode+L" · carousel reset to HOME";
 SetStatus(status.c_str());
}
static LRESULT CALLBACK WndProc(HWND h,UINT msg,WPARAM w,LPARAM l){switch(msg){
case WM_CREATE:
 gFont=CreateFontW(17,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 gTitle=CreateFontW(27,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
 gPanelBrush=CreateSolidBrush(RGB(20,34,25));gEditBrush=CreateSolidBrush(RGB(24,38,31));SetTimer(h,2,50,nullptr);if(InitializeGuideInput())SetStatus(L"GameInput v4 ready: Xbox Guide opens Quick Menu.");else SetStatus(L"GameInput runtime unavailable: Guide Quick Menu disabled; XInput controls remain active.");
 {HWND b=CreateWindowW(L"BUTTON",L"XEX INSPECT",WS_CHILD|WS_VISIBLE,514,82,160,42,h,(HMENU)ID_RUNTIME,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"Blades",WS_CHILD|WS_VISIBLE,24,82,150,42,h,(HMENU)ID_MODE_BLADES,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"NXE",WS_CHILD|WS_VISIBLE,184,82,150,42,h,(HMENU)ID_MODE_NXE,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"Metro",WS_CHILD|WS_VISIBLE,344,82,150,42,h,(HMENU)ID_MODE_METRO,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"GUIDE",WS_CHILD|WS_VISIBLE,0,82,140,42,h,(HMENU)ID_GUIDE,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);}
 gList=CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,24,145,650,300,h,(HMENU)ID_LIST,nullptr,nullptr);SendMessageW(gList,LB_SETITEMHEIGHT,0,42);
 {HWND b=CreateWindowW(L"BUTTON",L"+ ADD EXE / XEX",WS_CHILD|WS_VISIBLE,24,460,180,42,h,(HMENU)ID_ADD,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"▶ START GAME",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,214,460,180,42,h,(HMENU)ID_LAUNCH,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"REMOVE",WS_CHILD|WS_VISIBLE,404,460,150,42,h,(HMENU)ID_REMOVE,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);b=CreateWindowW(L"BUTTON",L"EXTRACT PE",WS_CHILD|WS_VISIBLE,564,460,140,42,h,(HMENU)ID_RUNTIME_EXTRACT,nullptr,nullptr);SendMessageW(b,WM_SETFONT,(WPARAM)gFont,TRUE);}
 gDetails=CreateWindowW(L"STATIC",L"GAME DETAILS   Select a title to see its file information.",WS_CHILD|WS_VISIBLE|SS_LEFT,24,455,700,34,h,nullptr,nullptr,nullptr);
 gSearch=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,24,132,500,34,h,(HMENU)ID_SEARCH,nullptr,nullptr);SendMessageW(gSearch,EM_SETCUEBANNER,TRUE,(LPARAM)L"Search your library…");
 gSort=CreateWindowW(L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST,534,132,160,180,h,(HMENU)ID_SORT,nullptr,nullptr);SendMessageW(gSort,CB_ADDSTRING,0,(LPARAM)L"Sort: Name");SendMessageW(gSort,CB_ADDSTRING,0,(LPARAM)L"Sort: File type");SendMessageW(gSort,CB_ADDSTRING,0,(LPARAM)L"Sort: Folder");SendMessageW(gSort,CB_SETCURSEL,0,0);
 gStatus=CreateWindowW(L"STATIC",L"READY · Add an XEX file to inspect it, or an EXE to open it in Windows.",WS_CHILD|WS_VISIBLE,24,555,700,34,h,nullptr,nullptr,nullptr);
 SendMessageW(gList,WM_SETFONT,(WPARAM)gFont,TRUE);SendMessageW(gSearch,WM_SETFONT,(WPARAM)gFont,TRUE);SendMessageW(gSort,WM_SETFONT,(WPARAM)gFont,TRUE);SendMessageW(gDetails,WM_SETFONT,(WPARAM)gFont,TRUE);SendMessageW(gStatus,WM_SETFONT,(WPARAM)gFont,TRUE);Load();LayoutDashboard(h);UpdateSelectionInfo();return 0;
case WM_COMMAND:switch(LOWORD(w)){case ID_SEARCH:if(HIWORD(w)==EN_CHANGE){Refresh();UpdateSelectionInfo();}return 0;case ID_LIST:if(HIWORD(w)==LBN_DBLCLK)Launch();else if(HIWORD(w)==LBN_SELCHANGE)UpdateSelectionInfo();return 0;case ID_SORT:if(HIWORD(w)==CBN_SELCHANGE){Refresh();UpdateSelectionInfo();}return 0;case ID_RUNTIME:{size_t n=SelectedItemIndex();if(n!=SIZE_MAX){std::wstring report;bool ok=InspectXex(gItems[n],report);if(ok)AppendXexImportReport(gItems[n],report);const auto saved=SaveXexInspectionReport(gItems[n],report);report+=saved.empty()?L"\\n\\nCould not save report to AllianceX360-reports.":L"\\n\\nSaved report: "+saved;MessageBoxW(h,report.c_str(),ok?L"XEX2 container inspection":L"XEX validation",ok?MB_ICONINFORMATION:MB_ICONERROR);}else SetStatus(L"Select an XEX title first.");return 0;}case ID_MODE_BLADES:Mode(L"Blades");return 0;case ID_MODE_NXE:Mode(L"NXE");return 0;case ID_MODE_METRO:Mode(L"Metro");return 0;case ID_GUIDE:ShowGuideQuickMenu(h);return 0;case ID_ADD:BrowseAdd();return 0;case ID_LAUNCH:Launch();return 0;case ID_RUNTIME_EXTRACT:{size_t n=SelectedItemIndex();if(n!=SIZE_MAX)ExportXexPe(gItems[n]);else SetStatus(L"Select an XEX title first.");return 0;}case ID_REFRESH:Refresh();UpdateSelectionInfo();SetStatus(L"Library refreshed.");return 0;case ID_REMOVE:{size_t n=SelectedItemIndex();if(n!=SIZE_MAX){gItems.erase(gItems.begin()+n);Refresh();Save();UpdateSelectionInfo();SetStatus(L"Removed from library.");}else SetStatus(L"Select an item to remove.");return 0;}}return 0;
case WM_SIZE:LayoutDashboard(h);InvalidateRect(h,nullptr,FALSE);return 0;
case WM_TIMER:
 if(w==1){double target=double(gCarouselIndex);double delta=target-gCarouselPosition;if(std::abs(delta)<0.015){gCarouselPosition=target;gCarouselAnimating=false;KillTimer(h,1);}else gCarouselPosition+=delta*0.24;InvalidateRect(h,nullptr,FALSE);return 0;}
 if(w==2){
  PollGuideButton(h);
  // Drive the retained guest through the scheduler-owned execution loop.
  if(gGuestSession&&!gGuestSession->executionStopped){
   const DWORD fault=RunGuestQuantumGuarded(gGuestSession.get());
   if(fault){
    auto& guest=*gGuestSession;
    const auto*thread=guest.scheduler.thread(guest.threadId);
    const uint32_t pc=thread?thread->context.pc:guest.result.entryPoint;
    wchar_t detail[256]{};
    std::swprintf(detail,std::size(detail),L"Guest CPU exception 0x%08X at PPC PC 0x%08X after %llu instructions.",
      static_cast<unsigned>(fault),static_cast<unsigned>(pc),static_cast<unsigned long long>(guest.executedInstructions));
    guest.stopReason=detail;
    guest.executionStopped=true;
    OutputDebugStringW(detail);
    OutputDebugStringW(L"\\n");
    SetStatus(L"GUEST STOPPED · CPU exception captured; dashboard remains active.");
   }else if(gGuestSession->executionStopped){
    SetStatus(gGuestSession->stopReason.c_str());
   }
  }
  UpdateGuestRuntimeStatus();
  DWORD now=GetTickCount();if(now-gControllerLastPoll<45)return 0;gControllerLastPoll=now;
  XINPUT_STATE state{};DWORD found=DWORD(-1);
  if(gControllerIndex< XUSER_MAX_COUNT&&XInputGetState(gControllerIndex,&state)==ERROR_SUCCESS)found=gControllerIndex;
  else {for(DWORD i=0;i<XUSER_MAX_COUNT;++i){XINPUT_STATE probe{};if(XInputGetState(i,&probe)==ERROR_SUCCESS){found=i;state=probe;break;}}}
  if(found==DWORD(-1)){if(gControllerIndex!=DWORD(-1)){gControllerIndex=DWORD(-1);gPreviousControllerButtons=0;SetStatus(L"Xbox controller disconnected. Keyboard remains available.");}return 0;}
  if(gControllerIndex!=found){gControllerIndex=found;gPreviousControllerButtons=0;SetStatus(L"Xbox controller connected (XInput).");}
  WORD buttons=state.Gamepad.wButtons;WORD pressed=WORD(buttons&~gPreviousControllerButtons);gPreviousControllerButtons=buttons;
  bool left=(pressed&XINPUT_GAMEPAD_DPAD_LEFT)!=0||state.Gamepad.sThumbLX<-18000;
  bool right=(pressed&XINPUT_GAMEPAD_DPAD_RIGHT)!=0||state.Gamepad.sThumbLX>18000;
  bool up=(pressed&XINPUT_GAMEPAD_DPAD_UP)!=0||state.Gamepad.sThumbLY>18000;
  bool down=(pressed&XINPUT_GAMEPAD_DPAD_DOWN)!=0||state.Gamepad.sThumbLY<-18000;
  if(left||right){gCarouselIndex=(gCarouselIndex+(right?1:4))%5;gCarouselAnimating=true;SetTimer(h,1,16,nullptr);InvalidateRect(h,nullptr,FALSE);}
  if(up||down){int count=(int)SendMessageW(gList,LB_GETCOUNT,0,0);if(count>0){int cur=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(cur<0)cur=0;else cur=(cur+(down?1:count-1))%count;SendMessageW(gList,LB_SETCURSEL,cur,0);SetFocus(gList);UpdateSelectionInfo();InvalidateRect(gList,nullptr,FALSE);}}
  if(pressed&XINPUT_GAMEPAD_A){if(gCarouselIndex==0){if(SendMessageW(gList,LB_GETCURSEL,0,0)>=0)Launch();else{SetFocus(gList);SetStatus(L"Choose a title in the local library.");}}else if(gCarouselIndex==1)SetStatus(L"SOCIAL selected. Xbox network services are not implemented.");else if(gCarouselIndex==2)SetStatus(L"MUSIC selected. Playback is not implemented.");else if(gCarouselIndex==3)SetStatus(L"VIDEO selected. Playback is not implemented.");else SetStatus(L"SYSTEM selected. Settings are coming next.");}
  if(pressed&XINPUT_GAMEPAD_B){SetFocus(h);SetStatus(L"Back: dashboard carousel focused.");}
  if(pressed&XINPUT_GAMEPAD_X){size_t n=SelectedItemIndex();if(n!=SIZE_MAX){std::wstring report;bool ok=InspectXex(gItems[n],report);if(ok)AppendXexImportReport(gItems[n],report);const auto saved=SaveXexInspectionReport(gItems[n],report);report+=saved.empty()?L"\\n\\nCould not save report to AllianceX360-reports.":L"\\n\\nSaved report: "+saved;MessageBoxW(h,report.c_str(),ok?L"XEX inspection":L"XEX validation",ok?MB_ICONINFORMATION:MB_ICONERROR);}else SetStatus(L"X: select an XEX title first.");}
  if(pressed&XINPUT_GAMEPAD_Y){size_t n=SelectedItemIndex();if(n!=SIZE_MAX)ExportXexPe(gItems[n]);else SetStatus(L"Y: select an XEX title first.");}
  if(pressed&XINPUT_GAMEPAD_START)SetStatus(L"Options: refresh library with F5 or use dashboard actions.");
  if(pressed&XINPUT_GAMEPAD_BACK){Refresh();UpdateSelectionInfo();SetStatus(L"Library refreshed (controller View/Back).");}
  return 0;
 }return 0;

case WM_GETMINMAXINFO:{auto*mm=reinterpret_cast<MINMAXINFO*>(l);mm->ptMinTrackSize.x=800;mm->ptMinTrackSize.y=720;return 0;}
case WM_ERASEBKGND:return 1;
case WM_CTLCOLORSTATIC:{HDC dc=(HDC)w;SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(190,224,194));return (LRESULT)(gPanelBrush?gPanelBrush:GetStockObject(BLACK_BRUSH));}
case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{HDC dc=(HDC)w;SetTextColor(dc,RGB(235,246,236));SetBkColor(dc,RGB(24,38,31));return (LRESULT)(gEditBrush?gEditBrush:GetStockObject(BLACK_BRUSH));}
case WM_DRAWITEM:{
 auto*di=reinterpret_cast<DRAWITEMSTRUCT*>(l);
 if(di&&di->CtlID==ID_LIST){
  const bool selected=(di->itemState&ODS_SELECTED)!=0;
  HBRUSH bg=CreateSolidBrush(selected?RGB(28,125,55):RGB(24,38,31));
  FillRect(di->hDC,&di->rcItem,bg);DeleteObject(bg);
  if(di->itemID!=static_cast<UINT>(-1)&&di->itemID<gVisibleItems.size()){
   wchar_t name[512]{};SendMessageW(gList,LB_GETTEXT,di->itemID,(LPARAM)name);
   SetBkMode(di->hDC,TRANSPARENT);
   SetTextColor(di->hDC,selected?RGB(255,255,255):RGB(222,238,225));
   HFONT old=static_cast<HFONT>(SelectObject(di->hDC,gFont));
   RECT text=di->rcItem;text.left+=18;text.right-=12;
   DrawTextW(di->hDC,name,-1,&text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
   SelectObject(di->hDC,old);
   HPEN p=CreatePen(PS_SOLID,1,selected?RGB(120,230,145):RGB(48,75,56));
   HGDIOBJ op=SelectObject(di->hDC,p);MoveToEx(di->hDC,di->rcItem.left+8,di->rcItem.bottom-1,nullptr);LineTo(di->hDC,di->rcItem.right-8,di->rcItem.bottom-1);SelectObject(di->hDC,op);DeleteObject(p);
  }
  if(di->itemState&ODS_FOCUS)DrawFocusRect(di->hDC,&di->rcItem);
  return TRUE;
 }
 break;
}
case WM_MEASUREITEM:{
 auto*mi=reinterpret_cast<MEASUREITEMSTRUCT*>(l);
 if(mi&&mi->CtlID==ID_LIST){mi->itemHeight=42;return TRUE;}
 break;
}
case WM_KEYDOWN:{
 if(w==VK_LEFT||w==VK_RIGHT){
  gCarouselIndex=(gCarouselIndex+(w==VK_RIGHT?1:4))%5;
  gCarouselAnimating=true;SetTimer(h,1,16,nullptr);SetFocus(h);InvalidateRect(h,nullptr,FALSE);
  return 0;
 }
 if(w==VK_DOWN||w==VK_UP){
  int count=(int)SendMessageW(gList,LB_GETCOUNT,0,0);
  if(count>0){int current=(int)SendMessageW(gList,LB_GETCURSEL,0,0);if(current<0)current=0;else current=(current+(w==VK_DOWN?1:count-1))%count;SendMessageW(gList,LB_SETCURSEL,current,0);SetFocus(gList);UpdateSelectionInfo();InvalidateRect(gList,nullptr,FALSE);}
  return 0;
 }
 if(w==VK_RETURN){
  if(gCarouselIndex==0){SetFocus(gList);SetStatus(L"GAMES selected. Choose a local title below.");}
  else if(gCarouselIndex==1)SetStatus(L"SOCIAL selected. Xbox profile and network services are not implemented yet.");
  else if(gCarouselIndex==2)SetStatus(L"MUSIC selected. Media playback is not implemented yet.");
  else if(gCarouselIndex==3)SetStatus(L"VIDEO selected. Media playback is not implemented yet.");
  else SetStatus(L"SYSTEM selected. Dashboard settings are coming next.");
  return 0;
 }
 if(w==VK_DELETE){size_t n=SelectedItemIndex();if(n!=SIZE_MAX){gItems.erase(gItems.begin()+n);Refresh();Save();UpdateSelectionInfo();SetStatus(L"Removed from library.");}return 0;}
 if(w==VK_F1){size_t n=SelectedItemIndex();if(n!=SIZE_MAX){std::wstring report;bool ok=InspectXex(gItems[n],report);if(ok){AppendXexMetadataReport(gItems[n],report);AppendXexImportReport(gItems[n],report);}const auto saved=SaveXexInspectionReport(gItems[n],report);report+=saved.empty()?L"\\n\\nCould not save report to AllianceX360-reports.":L"\\n\\nSaved report: "+saved;MessageBoxW(h,report.c_str(),ok?L"XEX2 advanced analysis":L"XEX validation failed",ok?MB_ICONINFORMATION:MB_ICONERROR);}else SetStatus(L"Select an XEX title first.");return 0;}
 if(w==VK_F2){size_t n=SelectedItemIndex();if(n!=SIZE_MAX)ExportXexPe(gItems[n]);else SetStatus(L"Select an XEX title first.");return 0;}
 if(w==VK_F10){ShowGuideQuickMenu(h);return 0;}
 if(w==VK_F5){Refresh();UpdateSelectionInfo();SetStatus(L"Library refreshed.");return 0;}
 if((GetKeyState(VK_CONTROL)&0x8000)&&w=='O'){BrowseAdd();return 0;}
 break;
}
case WM_PAINT:{
 PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);int width=r.right,height=r.bottom;
 // Theme palettes are dashboard-only; the library/runtime remains unchanged.
 COLORREF accent=gMode==L"Blades"?RGB(30,145,220):(gMode==L"Metro"?RGB(0,164,190):RGB(116,224,43));
 COLORREF accentDark=gMode==L"Blades"?RGB(18,75,145):(gMode==L"Metro"?RGB(0,88,112):RGB(45,112,48));
 COLORREF topColor=gMode==L"Blades"?RGB(232,244,255):(gMode==L"Metro"?RGB(230,250,250):RGB(245,251,241));
 COLORREF floorColor=gMode==L"Blades"?RGB(12,20,36):(gMode==L"Metro"?RGB(8,28,32):RGB(18,21,20));
 COLORREF textPrimary=gMode==L"Blades"?RGB(235,246,255):(gMode==L"Metro"?RGB(235,255,255):RGB(25,49,32));
 COLORREF textSecondary=gMode==L"Blades"?RGB(135,190,235):(gMode==L"Metro"?RGB(120,210,215):RGB(62,95,67));
 COLORREF floorLine=gMode==L"Blades"?RGB(36,58,92):(gMode==L"Metro"?RGB(25,70,78):RGB(74,87,78));
 COLORREF tileLabel=gMode==L"NXE"?RGB(29,55,34):RGB(230,245,250);
 // Theme-specific atmosphere and reflective floor.
 for(int y=0;y<height;y+=3){double t=double(y)/std::max(1,height);int red=int(GetRValue(topColor)*(1.0-t)+GetRValue(floorColor)*t),green=int(GetGValue(topColor)*(1.0-t)+GetGValue(floorColor)*t),blue=int(GetBValue(topColor)*(1.0-t)+GetBValue(floorColor)*t);HBRUSH b=CreateSolidBrush(RGB(red,green,blue));RECT band{0,y,width,std::min(height,y+3)};FillRect(dc,&band,b);DeleteObject(b);}
 int horizon=330;HPEN horizonPen=CreatePen(PS_SOLID,1,accentDark);HGDIOBJ oldPen=SelectObject(dc,horizonPen);MoveToEx(dc,0,horizon,nullptr);LineTo(dc,width,horizon);SelectObject(dc,oldPen);DeleteObject(horizonPen);
 for(int y=horizon+1;y<height;y+=5){int shade=std::min(95,18+(y-horizon)/3);HBRUSH b=CreateSolidBrush(RGB(shade,shade+3,shade+2));RECT band{0,y,width,std::min(height,y+5)};FillRect(dc,&band,b);DeleteObject(b);}
 // Soft floor perspective lines.
 HPEN floorPen=CreatePen(PS_SOLID,1,floorLine);oldPen=SelectObject(dc,floorPen);
 for(int i=-5;i<=5;++i){MoveToEx(dc,width/2+i*18,horizon,nullptr);LineTo(dc,width/2+i*95,height);}
 for(int y=horizon+28;y<height;y+=30){MoveToEx(dc,0,y,nullptr);LineTo(dc,width,y);}
 SelectObject(dc,oldPen);DeleteObject(floorPen);
 SetBkMode(dc,TRANSPARENT);SetTextColor(dc,textPrimary);
 if(gTitle)SelectObject(dc,gTitle);TextOutW(dc,24,16,L"AllianceX360",12);
 if(gFont)SelectObject(dc,gFont);SetTextColor(dc,textSecondary);
 const wchar_t*hint=L"XBOX 360  /  NXE EXPERIENCE";TextOutW(dc,26,51,hint,(int)wcslen(hint));
 const wchar_t*nav=L"HOME       GAMES       SOCIAL       MEDIA       SYSTEM";TextOutW(dc,24,96,nav,(int)wcslen(nav));
 // Perspective carousel: neighboring tiles recede; selected tile comes forward.
 for(int i=0;i<5;++i){
  double relative=double(i)-gCarouselPosition;
  while(relative>2.5)relative-=5.0;while(relative< -2.5)relative+=5.0;
  double distance=std::abs(relative);int size=int(158.0-std::min(1.0,distance)*53.0);
  int cx=width/2+int(relative*190.0),cy=226+int(distance*20.0);
  int left=cx-size/2,top=cy-size/2;
  COLORREF face=i==gCarouselIndex?accent:accentDark;
  POINT pts[4]={{left+10,top},{left+size,top+8},{left+size-10,top+size},{left,top+size-8}};
  HBRUSH tile=CreateSolidBrush(face);HPEN edge=CreatePen(PS_SOLID,i==gCarouselIndex?4:2,i==gCarouselIndex?RGB(245,255,255):accentDark);
  oldPen=SelectObject(dc,edge);HGDIOBJ oldBrush=SelectObject(dc,tile);Polygon(dc,pts,4);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(tile);DeleteObject(edge);
  const wchar_t* icon=gCarouselIcons[i];
  HFONT iconFont=CreateFontW(size/2,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
  oldPen=SelectObject(dc,GetStockObject(NULL_PEN));oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
  SetTextColor(dc,RGB(250,255,240));SelectObject(dc,iconFont);RECT ir{left,top+size/7,left+size,top+size*3/4};DrawTextW(dc,icon,-1,&ir,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  SelectObject(dc,gFont);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(iconFont);
  SetTextColor(dc,tileLabel);RECT label{cx-size,top+size+7,cx+size,top+size+34};DrawTextW(dc,gCarouselNames[i],-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
 }
 SetTextColor(dc,textPrimary);const wchar_t*carouselHint=L"◀  MOVE     ENTER  OPEN     A  SELECT";TextOutW(dc,24,337,carouselHint,(int)wcslen(carouselHint));
 // The local game library remains available below the carousel.
 HBRUSH panel=CreateSolidBrush(floorColor);HPEN border=CreatePen(PS_SOLID,1,accentDark);oldPen=SelectObject(dc,border);HGDIOBJ oldBrush=SelectObject(dc,panel);
 RoundRect(dc,18,370,std::max(140,width-18),std::max(550,height-178),12,12);
 SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(panel);DeleteObject(border);
 SetTextColor(dc,accent);const wchar_t*library=L"MY GAMES  /  LOCAL LIBRARY";TextOutW(dc,25,351,library,(int)wcslen(library));
 SetTextColor(dc,textSecondary);const wchar_t*footer=L"A  SELECT     B  BACK     START  OPTIONS";SIZE extent{};GetTextExtentPoint32W(dc,footer,(int)wcslen(footer),&extent);TextOutW(dc,std::max<int>(24,static_cast<int>(width)-extent.cx-24),height-29,footer,(int)wcslen(footer));
 EndPaint(h,&ps);return 0;
}
case WM_DESTROY:KillTimer(h,1);KillTimer(h,2);Save();
#if defined(ALLIANCE_HAS_GAMEINPUT)
 if(gGameInput){gGameInput->Release();gGameInput=nullptr;}
#endif
if(gFont)DeleteObject(gFont);if(gTitle)DeleteObject(gTitle);if(gPanelBrush)DeleteObject(gPanelBrush);if(gEditBrush)DeleteObject(gEditBrush);PostQuitMessage(0);return 0;
}return DefWindowProcW(h,msg,w,l);}

// Last-resort crash breadcrumb. This does not pretend to recover from an access
// violation; it records the exception so a silent process exit can be diagnosed.
static LONG WINAPI AllianceUnhandledExceptionFilter(EXCEPTION_POINTERS* info){
 char line[1024]{};
 size_t used=0;
 const DWORD code=(info&&info->ExceptionRecord)?info->ExceptionRecord->ExceptionCode:0;
 const ULONG_PTR address=(info&&info->ExceptionRecord)?reinterpret_cast<ULONG_PTR>(info->ExceptionRecord->ExceptionAddress):0;
 int n=std::snprintf(line+used,sizeof(line)-used,
   "AllianceX360 fatal exception: code=0x%08lX address=0x%016llX thread=%lu\\r\\n",
   static_cast<unsigned long>(code),static_cast<unsigned long long>(address),
   static_cast<unsigned long>(GetCurrentThreadId()));
 if(n>0)used=std::min<size_t>(static_cast<size_t>(n),sizeof(line)-1);
 if(info&&info->ContextRecord&&used<sizeof(line)-1){
  const CONTEXT& c=*info->ContextRecord;
#if defined(_M_X64) || defined(__x86_64__)
  n=std::snprintf(line+used,sizeof(line)-used,
    "RIP=0x%016llX RSP=0x%016llX RBP=0x%016llX\\r\\n",
    static_cast<unsigned long long>(c.Rip),static_cast<unsigned long long>(c.Rsp),static_cast<unsigned long long>(c.Rbp));
  if(n>0)used+=std::min<size_t>(static_cast<size_t>(n),sizeof(line)-used-1);
  n=std::snprintf(line+used,sizeof(line)-used,
    "RAX=0x%016llX RBX=0x%016llX RCX=0x%016llX RDX=0x%016llX\\r\\n",
    static_cast<unsigned long long>(c.Rax),static_cast<unsigned long long>(c.Rbx),
    static_cast<unsigned long long>(c.Rcx),static_cast<unsigned long long>(c.Rdx));
  if(n>0)used+=std::min<size_t>(static_cast<size_t>(n),sizeof(line)-used-1);
#else
  n=std::snprintf(line+used,sizeof(line)-used,"EIP=0x%08lX ESP=0x%08lX EBP=0x%08lX\\r\\n",
    static_cast<unsigned long>(c.Eip),static_cast<unsigned long>(c.Esp),static_cast<unsigned long>(c.Ebp));
  if(n>0)used+=std::min<size_t>(static_cast<size_t>(n),sizeof(line)-used-1);
#endif
  if(info->ExceptionRecord&&info->ExceptionRecord->NumberParameters>=2&&used<sizeof(line)-1){
   n=std::snprintf(line+used,sizeof(line)-used,"ExceptionInfo[0]=0x%016llX ExceptionInfo[1]=0x%016llX\\r\\n",
     static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[0]),
     static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[1]));
   if(n>0)used+=std::min<size_t>(static_cast<size_t>(n),sizeof(line)-used-1);
  }
 }
 HANDLE file=CreateFileA("AllianceX360-crash.log",FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(file!=INVALID_HANDLE_VALUE){DWORD written=0;WriteFile(file,line,static_cast<DWORD>(used),&written,nullptr);CloseHandle(file);}
 OutputDebugStringA(line);
 HANDLE dump=CreateFileA("AllianceX360-crash.dmp",GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(dump!=INVALID_HANDLE_VALUE){
  MINIDUMP_EXCEPTION_INFORMATION exceptionInfo{};
  exceptionInfo.ThreadId=GetCurrentThreadId();
  exceptionInfo.ExceptionPointers=info;
  exceptionInfo.ClientPointers=FALSE;
  MiniDumpWriteDump(GetCurrentProcess(),GetCurrentProcessId(),dump,
    static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs|MiniDumpWithHandleData),&exceptionInfo,nullptr,nullptr);
  CloseHandle(dump);
 }
 return EXCEPTION_EXECUTE_HANDLER;
}

int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){
 SetUnhandledExceptionFilter(AllianceUnhandledExceptionFilter);ACCEL keys[]={{FVIRTKEY|FCONTROL,'O',ID_ADD},{FVIRTKEY,VK_RETURN,ID_LAUNCH},{FVIRTKEY,VK_DELETE,ID_REMOVE},{FVIRTKEY,VK_F1,ID_RUNTIME},{FVIRTKEY,VK_F2,ID_RUNTIME_EXTRACT},{FVIRTKEY,VK_F5,ID_REFRESH},{FVIRTKEY,VK_F10,ID_GUIDE}};gAccelerators=CreateAcceleratorTableW(keys,(int)(sizeof(keys)/sizeof(keys[0])));WNDCLASSW wc{};wc.hInstance=inst;wc.lpfnWndProc=WndProc;wc.lpszClassName=L"AllianceStandaloneDashboard";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);HWND h=CreateWindowW(wc.lpszClassName,L"AllianceX360 Dashboard",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,900,700,nullptr,nullptr,inst,nullptr);if(!h)return 1;ShowWindow(h,show);UpdateWindow(h);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){if(!gAccelerators||!TranslateAcceleratorW(h,gAccelerators,&m)){TranslateMessage(&m);DispatchMessageW(&m);}}if(gAccelerators)DestroyAcceleratorTable(gAccelerators);return (int)m.wParam;}
