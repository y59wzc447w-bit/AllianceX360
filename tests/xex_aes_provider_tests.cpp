#include "../src/xex_aes_provider.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

int main() {
  using namespace alliance::runtime;
  alliance::crypto::XexImageKey key;
  assert(key.parseHex("00000000000000000000000000000000"));
  auto provider = MakeXexAesCbcProvider(key);

  // AES-128-CBC with a zero key and zero IV: decrypting E_K(0^128)
  // must produce one all-zero plaintext block.
  const std::array<uint8_t,16> cipher{
    0x66,0xe9,0x4b,0xd4,0xef,0x8a,0x2c,0x3b,
    0x88,0x4c,0xfa,0x59,0xca,0x34,0x2b,0x2e
  };
  std::vector<uint8_t> file(20,0x5a);
  std::copy(cipher.begin(),cipher.end(),file.begin()+4);

  for (uint32_t compression : {0u,2u}) {
    XexEncryptionMetadata metadata{};
    metadata.encryptionType=1; metadata.compressionType=compression;
    metadata.encryptedRegionOffset=4; metadata.encryptedRegionSize=16;
    metadata.regionBoundsValidated=true;
    std::vector<uint8_t> output;
    assert(provider(metadata,file,output));
    assert(output.size()==file.size());
    for (size_t i=4;i<20;++i) assert(output[i]==0);
    for (size_t i=0;i<4;++i) assert(output[i]==0x5a);
  }

  XexEncryptionMetadata basic{};
  basic.encryptionType=1; basic.compressionType=1;
  basic.encryptedRegionOffset=4; basic.encryptedRegionSize=16;
  basic.regionBoundsValidated=true;
  basic.basicBlocks.push_back({16,0});
  std::vector<uint8_t> output;
  assert(provider(basic,file,output));
  for (size_t i=4;i<20;++i) assert(output[i]==0);

  basic.encryptedRegionSize=15;
  assert(!provider(basic,file,output));
  return 0;
}
