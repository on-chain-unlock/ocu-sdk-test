#pragma once
/*
   BLAKE2 reference source code package - reference C implementations

   Copyright 2012, Samuel Neves <sneves@dei.uc.pt>.  You may use this under the
   terms of the CC0, the OpenSSL Licence, or the Apache Public License 2.0, at
   your option.  The terms of these licenses can be found at:

   - CC0 1.0 Universal : http://creativecommons.org/publicdomain/zero/1.0
   - OpenSSL license   : https://www.openssl.org/source/license.html
   - Apache 2.0        : http://www.apache.org/licenses/LICENSE-2.0

   More information about the BLAKE2 hash function can be found at
   https://blake2.net.
*/

#include <stdint.h>
#include <string.h>
#include <stdio.h>


// C++17 adaptation of the bundled CC0 BLAKE2b reference for one UUID.
// No symbols from the SDK or extra link dependencies. Portable byte order.
namespace ocu_web::detail {
inline void wipe(void* data,size_t n) noexcept {
    volatile unsigned char* p=static_cast<volatile unsigned char*>(data);
    while(n--) *p++=0;
}
inline uint64_t load64(const uint8_t* p) {
    uint64_t x=0;
    for(unsigned i=0;i<8;i++) x|=uint64_t(p[i])<<(8*i);
    return x;
}
inline uint64_t OCU_WEB_rotr64(uint64_t x,unsigned n) {return (x>>n)|(x<<(64-n));}
inline constexpr uint64_t blake2b_IV[8] =
{
  0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
  0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
  0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
  0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
};

inline constexpr uint8_t blake2b_sigma[12][16] =
{
  {  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15 } ,
  { 14, 10,  4,  8,  9, 15, 13,  6,  1, 12,  0,  2, 11,  7,  5,  3 } ,
  { 11,  8, 12,  0,  5,  2, 15, 13, 10, 14,  3,  6,  7,  1,  9,  4 } ,
  {  7,  9,  3,  1, 13, 12, 11, 14,  2,  6,  5, 10,  4,  0, 15,  8 } ,
  {  9,  0,  5,  7,  2,  4, 10, 15, 14,  1, 11, 12,  6,  8,  3, 13 } ,
  {  2, 12,  6, 10,  0, 11,  8,  3,  4, 13,  7,  5, 15, 14,  1,  9 } ,
  { 12,  5,  1, 15, 14, 13,  4, 10,  0,  7,  6,  3,  9,  2,  8, 11 } ,
  { 13, 11,  7, 14, 12,  1,  3,  9,  5,  0, 15,  4,  8,  6,  2, 10 } ,
  {  6, 15, 14,  9, 11,  3,  0,  8, 12,  2, 13,  7,  1,  4, 10,  5 } ,
  { 10,  2,  8,  4,  7,  6,  1,  5, 15, 11,  9, 14,  3, 12, 13 , 0 } ,
  {  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 15 } ,
  { 14, 10,  4,  8,  9, 15, 13,  6,  1, 12,  0,  2, 11,  7,  5,  3 }
};


#define OCU_WEB_G(r,i,a,b,c,d)                      \
  do {                                      \
    a = a + b + m[blake2b_sigma[r][2*i+0]]; \
    d = OCU_WEB_rotr64(d ^ a, 32);                  \
    c = c + d;                              \
    b = OCU_WEB_rotr64(b ^ c, 24);                  \
    a = a + b + m[blake2b_sigma[r][2*i+1]]; \
    d = OCU_WEB_rotr64(d ^ a, 16);                  \
    c = c + d;                              \
    b = OCU_WEB_rotr64(b ^ c, 63);                  \
  } while(0)

#define OCU_WEB_ROUND(r)                    \
  do {                              \
    OCU_WEB_G(r,0,v[ 0],v[ 4],v[ 8],v[12]); \
    OCU_WEB_G(r,1,v[ 1],v[ 5],v[ 9],v[13]); \
    OCU_WEB_G(r,2,v[ 2],v[ 6],v[10],v[14]); \
    OCU_WEB_G(r,3,v[ 3],v[ 7],v[11],v[15]); \
    OCU_WEB_G(r,4,v[ 0],v[ 5],v[10],v[15]); \
    OCU_WEB_G(r,5,v[ 1],v[ 6],v[11],v[12]); \
    OCU_WEB_G(r,6,v[ 2],v[ 7],v[ 8],v[13]); \
    OCU_WEB_G(r,7,v[ 3],v[ 4],v[ 9],v[14]); \
  } while(0)


// BLAKE2b-512, unkeyed, fanout=depth=1. Input is exactly 36 bytes.
inline void digestUuid(const char* uuid,uint8_t out[64]) noexcept {
    uint8_t block[128]{};
    memcpy(block,uuid,36);
    uint64_t m[16],v[16];
    for(unsigned i=0;i<16;++i) m[i]=load64(block+8*i);
    for(unsigned i=0;i<8;++i) v[i]=v[i+8]=blake2b_IV[i];
    v[0]^=0x01010040;
    v[12]^=36;
    v[14]=~v[14];
    OCU_WEB_ROUND(0);
    OCU_WEB_ROUND(1);
    OCU_WEB_ROUND(2);
    OCU_WEB_ROUND(3);
    OCU_WEB_ROUND(4);
    OCU_WEB_ROUND(5);
    OCU_WEB_ROUND(6);
    OCU_WEB_ROUND(7);
    OCU_WEB_ROUND(8);
    OCU_WEB_ROUND(9);
    OCU_WEB_ROUND(10);

    OCU_WEB_ROUND(11);
    for(unsigned i=0;i<8;i++) {
        uint64_t word=blake2b_IV[i]^v[i]^v[i+8]^(i?0:0x01010040);
        for(unsigned j=0;j<8;j++) out[8*i+j]=uint8_t(word>>(8*j));
    }
    wipe(block,sizeof block);wipe(m,sizeof m);wipe(v,sizeof v);
}
#undef OCU_WEB_G
#undef OCU_WEB_ROUND
}
