#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace alliance {
class Cpu {
public:
    explicit Cpu(std::vector<uint8_t> bytes) : memory(std::move(bytes)) {}
    std::array<uint64_t,32> registers{};
    uint64_t pc=0;
    uint64_t link=0;

    uint32_t Read32(uint64_t address) const {
        if((address&3) || address>memory.size() || memory.size()-address<4)
            throw std::runtime_error("Unaligned or unmapped memory access");
        uint32_t value=0;
        for(unsigned offset=0;offset<4;++offset)value=(value<<8)|memory[address+offset];
        return value;
    }
    void Write32(uint64_t address,uint32_t value){
        Read32(address);
        for(unsigned offset=0;offset<4;++offset)memory[address+offset]=static_cast<uint8_t>(value>>(24-offset*8));
    }
    void Step(){
        const auto instruction=Read32(pc);
        const auto opcode=instruction>>26;
        const auto target=(instruction>>21)&31;
        const auto base=(instruction>>16)&31;
        const auto immediate=static_cast<int64_t>(static_cast<int16_t>(instruction&65535));
        auto next=pc+4;
        switch(opcode){
        case 14:registers[target]=(base?registers[base]:0)+immediate;break;
        case 15:registers[target]=(base?registers[base]:0)+immediate*65536;break;
        case 24:registers[base]=registers[target]|(instruction&65535);break;
        case 32:registers[target]=Read32((base?registers[base]:0)+immediate);break;
        case 36:Write32((base?registers[base]:0)+immediate,static_cast<uint32_t>(registers[target]));break;
        case 18:{
            auto displacement=static_cast<int64_t>(instruction&0x03fffffc);
            if(displacement&0x02000000)displacement-=0x04000000;
            if(instruction&1)link=next;
            next=(instruction&2)?static_cast<uint64_t>(displacement):pc+displacement;
            break;
        }
        default:throw std::runtime_error("Unsupported PowerPC instruction");
        }
        pc=next;
    }
    void Run(size_t budget){for(size_t count=0;count<budget;++count)Step();}
private:
    std::vector<uint8_t> memory;
};

inline Cpu Demo(){
    std::vector<uint8_t> bytes(64);
    Cpu cpu(std::move(bytes));
    cpu.Write32(0,0x38600007);
    cpu.Write32(4,0x38830005);
    cpu.Write32(8,0x90800020);
    cpu.Write32(12,0x80a00020);
    return cpu;
}
}
