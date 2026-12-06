#include "../src/xex_encrypted_normal_pipeline.hpp"
#include <array>
#include <cassert>
#include <vector>
int main() {
  using namespace alliance::runtime;
  XexEncryptionMetadata metadata{};
  metadata.encryptionType=1; metadata.encryptedRegionOffset=0;
  metadata.encryptedRegionSize=32; metadata.regionBoundsValidated=true;
  std::vector<uint8_t> file(32,0);
  std::vector<uint8_t> image{0xAA};
  auto provider=[](const auto&,const auto&,auto& out) {
    out.assign(32,0); return true;
  };
  const std::array<uint8_t,20> hash{};
  auto status=RunEncryptedXexNormalLzxPipeline(metadata,file,provider,32,hash,15,image);
  assert(status==XexPipelineStatus::ExtractionFailure);
  assert(image.size()==1 && image[0]==0xAA); // output remains transactional
  return 0;
}
