#include "../src/xex_crypto.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

static uint8_t hexByte(char a,char b){
 auto digit=[](char c)->uint8_t{return c>='0'&&c<='9'?uint8_t(c-'0'):uint8_t(c-'a'+10);};
 return uint8_t((digit(a)<<4)|digit(b));
}
template<size_t N>static std::array<uint8_t,N> hexArray(const char(&text)[N*2+1]){
 std::array<uint8_t,N> out{};
 for(size_t i=0;i<N;++i)out[i]=hexByte(text[i*2],text[i*2+1]);
 return out;
}
int main(){
 const auto key=hexArray<16>("2b7e151628aed2a6abf7158809cf4f3c");
 const auto iv=hexArray<16>("000102030405060708090a0b0c0d0e0f");

 // NIST SP 800-38A AES-128-CBC four-block known-answer vector.
 const auto cipher=hexArray<64>(
   "7649abac8119b246cee98e9b12e9197d"
   "5086cb9b507219ee95db113a917678b2"
   "73bed6b8e3c1743b7116e69e22229516"
   "3ff1caa1681fac09120eca307586e1a7");
 const auto expected=hexArray<64>(
   "6bc1bee22e409f96e93d7e117393172a"
   "ae2d8a571e03ac9c9eb76fac45af8e51"
   "30c81c46a35ce411e5fbc1191a0a52ef"
   "f69f2445df4f9b17ad2b417be66c3710");
 std::vector<uint8_t> plain;
 if(!alliance::crypto::Aes128Cbc::decrypt(cipher.data(),cipher.size(),key,iv,plain)||
    plain.size()!=expected.size()||
    !std::equal(plain.begin(),plain.end(),expected.begin())){
  std::cerr<<"AES-128-CBC four-block NIST known-answer test failed\\n";return 1;
 }

 // The primitive is deliberately no-padding: partial blocks must fail closed
 // and must not leave stale plaintext in the caller's output vector.
 const uint8_t malformed[1]={0};
 if(alliance::crypto::Aes128Cbc::decrypt(malformed,sizeof malformed,key,iv,plain)||
    !plain.empty()){
  std::cerr<<"AES malformed-input rejection test failed\\n";return 2;
 }
 if(!alliance::crypto::Aes128Cbc::decrypt(nullptr,0,key,iv,plain)||!plain.empty()){
  std::cerr<<"AES empty-input handling test failed\\n";return 3;
 }
 std::cout<<"AES-128-CBC NIST multi-block and input-validation tests passed\\n";
 return 0;
}
