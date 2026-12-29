#pragma once
#include "cpu.h"
#include <algorithm>
#include <limits>
#include <span>

namespace alliance {
inline Cpu LoadElf(std::span<const uint8_t> file){
    auto field=[&](uint64_t offset,unsigned width){
        if(offset>file.size() || file.size()-offset<width)throw std::runtime_error("Truncated ELF header");
        uint64_t value=0;
        for(unsigned index=0;index<width;++index)value=(value<<8)|file[static_cast<size_t>(offset)+index];
        return value;
    };
    if(file.size()<64 || field(0,4)!=0x7f454c46)throw std::runtime_error("Not an ELF executable");
    if(file[4]!=2 || file[5]!=2 || file[6]!=1)throw std::runtime_error("Only big-endian ELF64 is supported");
    if(field(16,2)!=2 || field(18,2)!=21 || field(20,4)!=1)
        throw std::runtime_error("Expected a static PowerPC64 executable (ET_EXEC)");
    auto abi=field(48,4)&3;
    if(abi!=0 && abi!=2)throw std::runtime_error("ELFv1 function descriptors or unknown ELF ABI are not supported");
    if(field(52,2)!=64 || field(54,2)!=56)throw std::runtime_error("Invalid ELF header sizes");
    const auto entry=field(24,8),table=field(32,8),count=field(56,2);
    if(count==0 || count>128 || table>file.size() || count>(file.size()-table)/56)
        throw std::runtime_error("Invalid ELF segment table");
    struct Segment {uint64_t offset,address,filesize,size;unsigned flags;};
    std::vector<Segment> segments;
    uint64_t low=UINT64_MAX,high=0;
    bool executable=false;
    for(uint64_t index=0;index<count;++index){
        auto header=table+index*56;
        auto type=field(header,4);
        if(type==2 || type==3)throw std::runtime_error("Dynamic linking and interpreters are not supported");
        if(type!=1)continue;
        Segment segment{field(header+8,8),field(header+16,8),field(header+32,8),field(header+40,8),static_cast<unsigned>(field(header+4,4))};
        auto alignment=field(header+48,8);
        if(segment.filesize>segment.size || segment.offset>file.size() || segment.filesize>file.size()-segment.offset ||
            segment.size>UINT64_MAX-segment.address)
            throw std::runtime_error("Invalid ELF segment bounds");
        if(alignment>1 && ((alignment&(alignment-1)) || segment.address%alignment!=segment.offset%alignment))
            throw std::runtime_error("Invalid ELF segment alignment");
        if(!segment.size)continue;
        auto end=segment.address+segment.size;
        for(const auto& previous:segments)
            if(segment.address<previous.address+previous.size && previous.address<end)
                throw std::runtime_error("Overlapping ELF segments are not supported");
        low=std::min(low,segment.address);high=std::max(high,end);
        if((segment.flags&1) && !(entry&3) && entry>=segment.address && entry<end && end-entry>=4)executable=true;
        segments.push_back(segment);
    }
    if(segments.empty() || !executable)throw std::runtime_error("ELF entry is not inside an executable segment");
    constexpr uint64_t maxSpan=64*1024*1024,stackSize=1024*1024;
    if(high-low>maxSpan || high>UINT64_MAX-stackSize-4096)throw std::runtime_error("ELF address range exceeds prototype limits");
    auto stack=(high+4095)&~uint64_t(4095);
    auto end=stack+stackSize;
    std::vector<uint8_t> memory(static_cast<size_t>(end-low),0);
    std::vector<MemoryRegion> regions;
    for(const auto& segment:segments){
        std::copy_n(file.begin()+static_cast<size_t>(segment.offset),static_cast<size_t>(segment.filesize),memory.begin()+static_cast<size_t>(segment.address-low));
        regions.push_back({segment.address,segment.size,segment.flags&7});
    }
    regions.push_back({stack,stackSize,6});
    Cpu cpu(std::move(memory),low,std::move(regions));
    cpu.pc=entry;
    cpu.registers[1]=(end-256)&~uint64_t(15);
    return cpu;
}
}
