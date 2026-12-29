#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace alliance {
struct MemoryRegion {
    uint64_t start;
    uint64_t size;
    unsigned flags;
};
class Cpu {
public:
    explicit Cpu(std::vector<uint8_t> bytes,uint64_t base=0,std::vector<MemoryRegion> regions={})
        : memory(std::move(bytes)),memoryBase(base),mappings(std::move(regions)) {pc=base;}
    std::array<uint64_t,32> registers{};
    uint64_t pc=0;
    uint64_t link=0;
    uint64_t counter=0;
    uint32_t condition=0;
    uint32_t xer=0;

    uint64_t Read(uint64_t address,unsigned width,unsigned permission=4) const {
        Check(address,width,permission);
        uint64_t value=0;
        for(unsigned offset=0;offset<width;++offset)value=(value<<8)|memory[address-memoryBase+offset];
        return value;
    }
    void Write(uint64_t address,uint64_t value,unsigned width){
        Check(address,width,2);
        for(unsigned offset=0;offset<width;++offset)
            memory[address-memoryBase+offset]=static_cast<uint8_t>(value>>(8*(width-offset-1)));
    }

    uint32_t Read32(uint64_t address) const {
        return static_cast<uint32_t>(Read(address,4));
    }
    void Write32(uint64_t address,uint32_t value){
        Write(address,value,4);
    }
    void Step(){
        const auto instruction=static_cast<uint32_t>(Read(pc,4,1));
        const auto opcode=instruction>>26;
        const auto target=(instruction>>21)&31;
        const auto base=(instruction>>16)&31;
        const auto source=(instruction>>11)&31;
        const auto address=(base?registers[base]:0)+static_cast<int64_t>(static_cast<int16_t>(instruction));
        const auto immediate=static_cast<int64_t>(static_cast<int16_t>(instruction&65535));
        auto next=pc+4;
        switch(opcode){
        case 10:case 11:{
            auto left=registers[base];
            bool wide=(instruction&0x200000)!=0;
            auto right=opcode==11?static_cast<uint64_t>(immediate):instruction&65535;
            Compare((instruction>>23)&7,left,right,opcode==11,wide);
            break;
        }
        case 14:registers[target]=(base?registers[base]:0)+immediate;break;
        case 15:registers[target]=(base?registers[base]:0)+immediate*65536;break;
        case 24:registers[base]=registers[target]|(instruction&65535);break;
        case 25:registers[base]=registers[target]|(uint64_t(instruction&65535)<<16);break;
        case 26:registers[base]=registers[target]^(instruction&65535);break;
        case 27:registers[base]=registers[target]^(uint64_t(instruction&65535)<<16);break;
        case 28:case 29:
            registers[base]=registers[target]&(uint64_t(instruction&65535)<<(opcode==29?16:0));
            Record(registers[base]);break;
        case 32:case 33:case 34:case 35:case 36:case 37:case 38:case 39:
        case 40:case 41:case 42:case 43:case 44:case 45:{
            bool update=(opcode&1)!=0;
            auto operation=opcode&~1u;
            bool load=operation==32 || operation==34 || operation==40 || operation==42;
            unsigned width=(operation==32 || operation==36)?4:(operation==34 || operation==38)?1:2;
            if(update && (!base || (load && base==target)))throw std::runtime_error("Invalid load/store update encoding");
            if(load){
                auto value=Read(address,width);
                registers[target]=operation==42?static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(value))):value;
            }else Write(address,registers[target],width);
            if(update)registers[base]=address;
            break;
        }
        case 58:case 62:{
            auto variant=instruction&3;
            if(variant>1 && !(opcode==58 && variant==2))throw std::runtime_error("Unsupported doubleword load/store variant");
            bool update=variant==1;
            if(update && (!base || (opcode==58 && base==target)))throw std::runtime_error("Invalid doubleword update encoding");
            auto displacement=static_cast<int64_t>(static_cast<int16_t>(instruction&0xfffc));
            auto effective=(base?registers[base]:0)+displacement;
            if(opcode==62)Write(effective,registers[target],8);
            else{
                auto value=Read(effective,variant==2?4:8);
                registers[target]=variant==2?static_cast<uint64_t>(static_cast<int64_t>(std::bit_cast<int32_t>(static_cast<uint32_t>(value)))):value;
            }
            if(update)registers[base]=effective;
            break;
        }
        case 16:{
            auto displacement=static_cast<int64_t>(static_cast<int16_t>(instruction&0xfffc));
            if(Branch(target,base))next=(instruction&2)?static_cast<uint64_t>(displacement):pc+displacement;
            if(instruction&1)link=pc+4;
            break;
        }
        case 19:{
            auto extended=(instruction>>1)&1023;
            if(extended!=16 && extended!=528)throw std::runtime_error("Unsupported branch instruction");
            if(extended==528 && !(target&4))throw std::runtime_error("Invalid bcctr encoding");
            auto destination=(extended==16?link:counter)&~uint64_t(3);
            if(Branch(target,base))next=destination;
            if(instruction&1)link=pc+4;
            break;
        }
        case 31:{
            auto extended=(instruction>>1)&1023;
            uint64_t value=0;
            switch(extended){
            case 0:case 32:
                Compare((instruction>>23)&7,registers[base],registers[source],extended==0,(instruction&0x200000)!=0);
                break;
            case 266:case 40:
                value=extended==266?registers[base]+registers[source]:registers[source]-registers[base];
                registers[target]=value;if(instruction&1)Record(value);break;
            case 28:case 444:case 316:case 124:
                if(extended==28)value=registers[target]&registers[source];
                else if(extended==444)value=registers[target]|registers[source];
                else if(extended==316)value=registers[target]^registers[source];
                else value=~(registers[target]|registers[source]);
                registers[base]=value;if(instruction&1)Record(value);break;
            case 339:case 467:{
                auto special=((instruction>>16)&31)|((instruction>>6)&0x3e0);
                uint64_t* destination=nullptr;
                if(special==8)destination=&link;
                else if(special==9)destination=&counter;
                else if(special==1){
                    if(extended==339)registers[target]=xer;
                    else xer=static_cast<uint32_t>(registers[target]);
                    break;
                }else throw std::runtime_error("Unsupported special register");
                if(extended==339)registers[target]=*destination;else *destination=registers[target];
                break;
            }
            default:throw std::runtime_error("Unsupported extended instruction");
            }
            break;
        }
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
    uint64_t memoryBase;
    std::vector<MemoryRegion> mappings;
    void Check(uint64_t address,unsigned width,unsigned permission) const {
        if((width!=1 && width!=2 && width!=4 && width!=8) || (address&(width-1)) ||
            address<memoryBase || address-memoryBase>memory.size() || memory.size()-(address-memoryBase)<width)
            throw std::runtime_error("Unaligned or unmapped memory access");
        if(!mappings.empty()){
            for(const auto& region:mappings)
                if(address>=region.start && address-region.start<=region.size &&
                    region.size-(address-region.start)>=width && (region.flags&permission)==permission)return;
            throw std::runtime_error("Memory access denied by segment permissions");
        }
    }
    void Compare(unsigned field,uint64_t left,uint64_t right,bool signedCompare,bool wide){
        if(!wide){
            left=signedCompare?static_cast<uint64_t>(static_cast<int64_t>(std::bit_cast<int32_t>(static_cast<uint32_t>(left)))):static_cast<uint32_t>(left);
            right=signedCompare?static_cast<uint64_t>(static_cast<int64_t>(std::bit_cast<int32_t>(static_cast<uint32_t>(right)))):static_cast<uint32_t>(right);
        }
        bool less=signedCompare?std::bit_cast<int64_t>(left)<std::bit_cast<int64_t>(right):left<right;
        uint32_t bits=(left==right?2:less?8:4)|((xer>>31)&1);
        unsigned shift=28-field*4;
        condition=(condition&~(15u<<shift))|(bits<<shift);
    }
    void Record(uint64_t value){Compare(0,value,0,true,true);}
    bool Branch(unsigned options,unsigned index){
        if(!(options&4))--counter;
        bool countOk=(options&4)||((counter!=0)!=bool(options&2));
        bool conditionOk=(options&16)||bool((condition>>(31-index))&1)==bool(options&8);
        return countOk && conditionOk;
    }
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
inline Cpu LoopDemo(){
    Cpu cpu(std::vector<uint8_t>(256));
    const uint32_t program[]={0x38600000,0x38800001,0x38a00006,0x7c632214,
        0x38840001,0x7c042800,0x4180fff4,0x90600080};
    for(size_t index=0;index<std::size(program);++index)cpu.Write32(index*4,program[index]);
    return cpu;
}
}
