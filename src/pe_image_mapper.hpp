#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "xex_image.hpp"

namespace alliance::runtime {
enum class PeMapStatus:uint8_t{Mapped,InvalidImage,UnsupportedMachine,UnsupportedRebase,RelocationInvalid,BoundsError,MemoryError};
struct PeMapResult{PeMapStatus status=PeMapStatus::InvalidImage;uint32_t base=0,size=0,entryPoint=0;};
class PeImageMapper{
 static uint16_t le16(const uint8_t*p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
 static uint32_t le32(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
 static bool range(size_t total,uint64_t off,uint64_t len){return off<=total&&len<=uint64_t(total)-off;}
public:
 template<class Memory> PeMapResult map(const std::vector<uint8_t>&file,uint32_t guestBase,Memory&memory)const{
  if(file.size()<0x40||file[0]!='M'||file[1]!='Z')return{PeMapStatus::InvalidImage};
  const uint32_t pe=le32(file.data()+0x3c);
  if(!range(file.size(),pe,24)||file[pe]!='P'||file[pe+1]!='E'||file[pe+2]||file[pe+3])return{PeMapStatus::InvalidImage};
  const uint8_t*coff=file.data()+pe+4;
  const uint16_t machine=le16(coff),sections=le16(coff+2),optionalSize=le16(coff+16);
  if(machine!=0x01f0&&machine!=0x01f2)return{PeMapStatus::UnsupportedMachine};
  if(!sections||sections>96||!range(file.size(),uint64_t(pe)+24,optionalSize)||optionalSize<96)return{PeMapStatus::InvalidImage};
  const uint8_t*opt=coff+20;
  if(le16(opt)!=0x10b)return{PeMapStatus::InvalidImage}; // PE32 only
  const uint32_t preferred=le32(opt+28),imageSize=le32(opt+56),headersSize=le32(opt+60),entryRva=le32(opt+16);
  if(!imageSize||imageSize>256u*1024u*1024u||!headersSize||headersSize>imageSize||
     !range(file.size(),0,headersSize)||!range(imageSize,entryRva,1))return{PeMapStatus::BoundsError};
  const uint32_t relocationDelta=guestBase-preferred;
  const uint64_t sectionTable=uint64_t(pe)+24+optionalSize;
  if(!range(file.size(),sectionTable,uint64_t(sections)*40))return{PeMapStatus::BoundsError};
  std::vector<uint8_t> mapped;
  try{mapped.assign(imageSize,0);}catch(...){return{PeMapStatus::MemoryError};}
  std::copy_n(file.data(),headersSize,mapped.data());
  std::vector<std::pair<uint32_t,uint32_t>> virtualRanges;
  bool entryExecutable=false;
  try{virtualRanges.reserve(sections);}catch(...){return{PeMapStatus::MemoryError};}
  for(uint16_t i=0;i<sections;++i){
   const uint8_t*sh=file.data()+sectionTable+uint64_t(i)*40;
   const uint32_t virtualSize=le32(sh+8),virtualAddress=le32(sh+12),rawSize=le32(sh+16),rawOffset=le32(sh+20);
   const uint32_t span=std::max(virtualSize,rawSize);
   if(!span)continue;
   if(virtualAddress<headersSize||!range(imageSize,virtualAddress,span)||!range(file.size(),rawOffset,rawSize))
    return{PeMapStatus::BoundsError};
   const uint32_t sectionEnd=virtualAddress+span;
   for(const auto&prior:virtualRanges)
    if(virtualAddress<prior.second&&prior.first<sectionEnd)return{PeMapStatus::BoundsError};
   virtualRanges.emplace_back(virtualAddress,sectionEnd);
   if(entryRva>=virtualAddress&&entryRva<sectionEnd&&(le32(sh+36)&0x20000000u))entryExecutable=true;
   if(rawSize)std::copy_n(file.data()+rawOffset,rawSize,mapped.data()+virtualAddress);
  }
  if(!entryExecutable)return{PeMapStatus::InvalidImage};
  // Apply PE32 IMAGE_REL_BASED_HIGHLOW fixups when the guest load address
  // differs from ImageBase. Unsupported relocation kinds fail closed.
  if(relocationDelta){
   if(optionalSize<96u+6u*8u||le32(opt+92u)<=5u)return{PeMapStatus::RelocationInvalid};
   const uint32_t relocRva=le32(opt+96u+5u*8u),relocSize=le32(opt+96u+5u*8u+4u);
   if(!relocRva||relocSize<8u||!range(imageSize,relocRva,relocSize))
    return{PeMapStatus::RelocationInvalid};
   uint32_t cursor=0;
   while(cursor<relocSize){
    if(relocSize-cursor<8u)return{PeMapStatus::RelocationInvalid};
    const uint8_t*block=mapped.data()+relocRva+cursor;
    const uint32_t pageRva=le32(block),blockSize=le32(block+4);
    if(blockSize<8u||(blockSize&1u)||blockSize>relocSize-cursor||
       (pageRva&0xfffu)!=0u||!range(imageSize,pageRva,1u))
     return{PeMapStatus::RelocationInvalid};
    for(uint32_t pos=8u;pos<blockSize;pos+=2u){
     const uint16_t item=le16(block+pos),type=item>>12,offset=item&0xfffu;
     if(type==0)continue; // IMAGE_REL_BASED_ABSOLUTE padding
     if(type!=3)return{PeMapStatus::RelocationInvalid}; // HIGHLOW
     const uint64_t targetRva=uint64_t(pageRva)+offset;
     // HIGHLOW fixups must fit wholly within their 4 KiB relocation page.
     if(offset>0xffcu||!range(imageSize,targetRva,4u))
      return{PeMapStatus::RelocationInvalid};
     uint8_t*value=mapped.data()+targetRva;
     uint32_t oldValue=le32(value),fixed=oldValue+relocationDelta;
     value[0]=uint8_t(fixed);value[1]=uint8_t(fixed>>8);
     value[2]=uint8_t(fixed>>16);value[3]=uint8_t(fixed>>24);
    }
    cursor+=blockSize;
   }
   if(cursor!=relocSize)return{PeMapStatus::RelocationInvalid};
  }
  if(uint64_t(guestBase)+imageSize>0x100000000ull)return{PeMapStatus::BoundsError};
  alliance::runtime::XexMappedImage mappedImage{};
  const auto mapStatus=alliance::runtime::MapValidatedXexImage(
      guestBase,guestBase+entryRva,mapped,
      [&](uint32_t base,size_t size){return memory.reserve(base,size);},
      [&](uint32_t address,const uint8_t*data,size_t size){return memory.write(address,data,size);},
      [&](uint32_t base){return memory.release(base);},mappedImage);
  if(mapStatus!=alliance::runtime::XexImageMapStatus::Success)
   return{PeMapStatus::MemoryError};
  return{PeMapStatus::Mapped,mappedImage.base,mappedImage.size,mappedImage.entryPoint};
 }
};
}

