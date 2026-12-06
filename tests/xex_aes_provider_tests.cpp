#include "../src/xex_aes_provider.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

int main() {
  using namespace alliance::runtime;
  // NIST SP 800-38A AES-128-ECB known-answer test.
  const std::array<uint8_t,16> ecbKey{
    0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,
    0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c
  };
  const std::array<uint8_t,16> ecbCipher{
    0x3a,0xd7,0x7b,0xb4,0x0d,0x7a,0x36,0x60,
    0xa8,0x9e,0xca,0xf3,0x24,0x66,0xef,0x97
  };
  const std::array<uint8_t,16> ecbPlain{
    0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,
    0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a
  };
  std::vector<uint8_t> ecbOutput;
  assert(alliance::crypto::Aes128Ecb::decrypt(ecbCipher.data(),16,ecbKey,ecbOutput));
  assert(ecbOutput.size()==16);
  assert(std::equal(ecbOutput.begin(),ecbOutput.end(),ecbPlain.begin()));

  alliance::crypto::XexImageKey key;
  assert(key.parseHex("00000000000000000000000000000000"));
  auto provider = MakeXexAesCbcProvider(key);

  // XEX2 Devkit wrapping key is 16 zero bytes. zero-IV AES-128-CBC decrypting
  // AES_0(0^128) must recover the all-zero per-image key.
  const std::array<uint8_t,16> wrappedZeroImageKey{
    0x66,0xe9,0x4b,0xd4,0xef,0x8a,0x2c,0x3b,
    0x88,0x4c,0xfa,0x59,0xca,0x34,0x2b,0x2e
  };
  alliance::crypto::XexImageKey unwrappedDevkitKey;
  assert(UnwrapXex2DevkitImageKey(wrappedZeroImageKey,unwrappedDevkitKey));
  assert(unwrappedDevkitKey.valid());
  assert(std::all_of(unwrappedDevkitKey.get()->begin(),
                     unwrappedDevkitKey.get()->end(),
                     [](uint8_t b){return b==0;}));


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

  // NIST SP 800-38A AES-128-CBC two-block vector. Basic compression
  // splits the encrypted stream into two data blocks; CBC chaining must
  // continue across the boundary rather than resetting the IV.
  alliance::crypto::XexImageKey nistKey;
  assert(nistKey.parseHex("2b7e151628aed2a6abf7158809cf4f3c"));
  auto nistProvider = MakeXexAesCbcProvider(nistKey);
  const std::array<uint8_t,32> nistCipher{
    0x76,0x49,0xab,0xac,0x81,0x19,0xb2,0x46,
    0xce,0xe9,0x8e,0x9b,0x12,0xe9,0x19,0x7d,
    0x50,0x86,0xcb,0x9b,0x50,0x72,0x19,0xee,
    0x95,0xdb,0x11,0x3a,0x91,0x76,0x78,0xb2
  };
  const std::array<uint8_t,32> nistPlain{
    0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,
    0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a,
    0xae,0x2d,0x8a,0x57,0x1e,0x03,0xac,0x9c,
    0x9e,0xb7,0x6f,0xac,0x45,0xaf,0x8e,0x51
  };
  std::vector<uint8_t> basicFile(36,0xa5);
  std::copy(nistCipher.begin(),nistCipher.end(),basicFile.begin()+4);
  XexEncryptionMetadata chained{};
  chained.encryptionType=1; chained.compressionType=1;
  chained.encryptedRegionOffset=4; chained.encryptedRegionSize=32;
  chained.regionBoundsValidated=true;
  chained.basicBlocks.push_back({16,0});
  chained.basicBlocks.push_back({16,0});
  std::vector<uint8_t> chainedOutput;
  assert(nistProvider(chained,basicFile,chainedOutput));
  assert(chainedOutput.size()==basicFile.size());
  for(size_t i=0;i<nistPlain.size();++i)
    assert(chainedOutput[4+i]==nistPlain[i]);
  for(size_t i=0;i<4;++i) assert(chainedOutput[i]==0xa5);

  // A zero-filled expansion span consumes no ciphertext and must not
  // disturb CBC chaining between adjacent packed data blocks.
  chained.basicBlocks.clear();
  chained.basicBlocks.push_back({16,16});
  chained.basicBlocks.push_back({16,0});
  assert(nistProvider(chained,basicFile,chainedOutput));
  for(size_t i=0;i<16;++i) assert(chainedOutput[4+i]==nistPlain[i]);
  for(size_t i=0;i<16;++i) assert(chainedOutput[20+i]==nistPlain[16+i]);

  // Malformed Basic block metadata must fail without modifying caller output.
  std::vector<uint8_t> sentinel{0x11,0x22,0x33};
  output=sentinel;
  XexEncryptionMetadata malformed=chained;
  malformed.encryptedRegionSize=32;
  malformed.basicBlocks.clear();
  malformed.basicBlocks.push_back({16,0}); // leaves half the encrypted region uncovered
  assert(!nistProvider(malformed,basicFile,output));
  assert(output==sentinel);
  malformed.basicBlocks.clear();
  malformed.basicBlocks.push_back({48,0}); // block exceeds the encrypted region
  assert(!nistProvider(malformed,basicFile,output));
  assert(output==sentinel);
  malformed.basicBlocks.clear();
  malformed.basicBlocks.push_back({15,17}); // AES-CBC data size is not block aligned
  malformed.basicBlocks.push_back({17,0});
  assert(!nistProvider(malformed,basicFile,output));
  assert(output==sentinel);

  basic.encryptedRegionSize=15;
  assert(!provider(basic,file,output));
  assert(output==sentinel);
  return 0;
}
