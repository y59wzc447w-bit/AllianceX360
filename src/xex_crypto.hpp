#pragma once

// Standalone AES-128-CBC primitive for caller-authorized key material.
// This does not derive/decrypt Xbox console keys or define XEX page semantics.
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace alliance::crypto {

class Aes128Ecb {
public:
 static bool decrypt(const uint8_t* input,size_t inputSize,
                     const std::array<uint8_t,16>& key,
                     std::vector<uint8_t>& output) {
  output.clear();
  if((inputSize&&!input)||(inputSize%16)!=0||
     inputSize>static_cast<size_t>(std::numeric_limits<ULONG>::max()))
   return false;
  if(!inputSize)return true;
  BCRYPT_ALG_HANDLE algorithm=nullptr;
  BCRYPT_KEY_HANDLE aesKey=nullptr;
  std::vector<uint8_t> keyObject;
  bool success=false;
  do {
   if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_AES_ALGORITHM,nullptr,0)<0)break;
   if(BCryptSetProperty(algorithm,BCRYPT_CHAINING_MODE,
       reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
       sizeof(BCRYPT_CHAIN_MODE_ECB),0)<0)break;
   ULONG objectLength=0,returned=0;
   if(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,
       reinterpret_cast<PUCHAR>(&objectLength),sizeof(objectLength),&returned,0)<0||
       returned!=sizeof(objectLength)||!objectLength)break;
   keyObject.resize(objectLength);
   if(BCryptGenerateSymmetricKey(algorithm,&aesKey,keyObject.data(),objectLength,
       const_cast<PUCHAR>(key.data()),static_cast<ULONG>(key.size()),0)<0)break;
   output.resize(inputSize);
   ULONG written=0;
   if(BCryptDecrypt(aesKey,const_cast<PUCHAR>(input),static_cast<ULONG>(inputSize),
       nullptr,nullptr,0,output.data(),static_cast<ULONG>(output.size()),&written,0)<0||
       written!=inputSize){output.clear();break;}
   success=true;
  } while(false);
  if(aesKey)BCryptDestroyKey(aesKey);
  if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
  if(!success)output.clear();
  return success;
 }
};

class Aes128Cbc {
public:
 static bool decrypt(const uint8_t* input,size_t inputSize,
                     const std::array<uint8_t,16>& key,
                     const std::array<uint8_t,16>& iv,
                     std::vector<uint8_t>& output) {
  output.clear();
  if((inputSize&&!input)||(inputSize%16)!=0||
     inputSize>static_cast<size_t>(std::numeric_limits<ULONG>::max()))
   return false;
  if(!inputSize)return true;

  BCRYPT_ALG_HANDLE algorithm=nullptr;
  BCRYPT_KEY_HANDLE aesKey=nullptr;
  std::vector<uint8_t> keyObject;
  bool success=false;
  do {
   if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_AES_ALGORITHM,nullptr,0)<0)break;
   if(BCryptSetProperty(algorithm,BCRYPT_CHAINING_MODE,
       reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)),
       sizeof(BCRYPT_CHAIN_MODE_CBC),0)<0)break;

   ULONG objectLength=0,returned=0;
   if(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,
       reinterpret_cast<PUCHAR>(&objectLength),sizeof(objectLength),&returned,0)<0||
       returned!=sizeof(objectLength)||!objectLength)break;
   keyObject.resize(objectLength);
   if(BCryptGenerateSymmetricKey(algorithm,&aesKey,keyObject.data(),objectLength,
       const_cast<PUCHAR>(key.data()),static_cast<ULONG>(key.size()),0)<0)break;

   output.resize(inputSize);
   auto mutableIv=iv;
   ULONG written=0;
   if(BCryptDecrypt(aesKey,const_cast<PUCHAR>(input),static_cast<ULONG>(inputSize),
       nullptr,mutableIv.data(),static_cast<ULONG>(mutableIv.size()),
       output.data(),static_cast<ULONG>(output.size()),&written,0)<0||
       written!=inputSize) {
    output.clear();
    break;
   }
   success=true;
  } while(false);

  if(aesKey)BCryptDestroyKey(aesKey);
  if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
  if(!success)output.clear();
  return success;
 }
};

} // namespace alliance::crypto
