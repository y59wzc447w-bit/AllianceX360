#include "../src/xex_decrypt_stage.hpp"
#include <cassert>
#include <vector>

int main() {
  using namespace alliance::runtime;
  std::vector<uint8_t> input(64, 0xA5), output{0x11};
  XexEncryptionMetadata m{};
  m.encryptionType=1; m.compressionType=2;
  m.encryptedRegionOffset=16; m.encryptedRegionSize=32;
  m.regionBoundsValidated=true;

  auto missing=RunXexDecryptStage(m,input,{},output);
  assert(missing.status==XexDecryptStageStatus::MissingKeyProvider);
  assert(output.size()==1 && output[0]==0x11);

  XexDecryptProvider provider=[](const XexEncryptionMetadata& meta,
      const std::vector<uint8_t>& source,std::vector<uint8_t>& plain) {
    assert(meta.encryptedRegionOffset==16 && meta.encryptedRegionSize==32);
    plain.assign(source.begin()+16,source.begin()+48);
    return true;
  };
  auto ok=RunXexDecryptStage(m,input,provider,output);
  assert(ok.status==XexDecryptStageStatus::Success && ok.outputBytes==32);
  assert(output.size()==32 && output[0]==0xA5);

  XexDecryptProvider failing=[](const auto&,const auto&,auto&){return false;};
  auto fail=RunXexDecryptStage(m,input,failing,output);
  assert(fail.status==XexDecryptStageStatus::DecryptFailed);
  assert(output.size()==32); // transactional: prior output preserved

  m.regionBoundsValidated=false;
  assert(RunXexDecryptStage(m,input,provider,output).status==
         XexDecryptStageStatus::InvalidRegion);
  return 0;
}
