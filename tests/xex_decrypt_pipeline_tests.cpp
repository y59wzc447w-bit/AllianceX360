#include "../src/xex_decrypt_pipeline.hpp"
#include <cassert>
#include <vector>
int main(){
 using namespace alliance::runtime;
 XexEncryptionMetadata m{};m.encryptionType=1;m.encryptedRegionOffset=4;
 m.encryptedRegionSize=8;m.regionBoundsValidated=true;
 std::vector<uint8_t> bytes(16,0x42);bool continued=false;
 auto provider=[](const auto&,const auto&in,auto&out){out.assign(in.begin()+4,in.begin()+12);return true;};
 auto status=RunEncryptedXexPipeline(m,bytes,provider,[&](const auto&plain){
   continued=true;return plain.size()==8&&plain[0]==0x42;
 });
 assert(status==XexPipelineStatus::Success&&continued);
 continued=false;
 status=RunEncryptedXexPipeline(m,bytes,{},[&](const auto&){continued=true;return true;});
 assert(status==XexPipelineStatus::DecryptFailure&&!continued);
 return 0;
}