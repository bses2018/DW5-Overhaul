// Paints one sheet without the game: sheet_test in.bin width height out.bin (raw DXT5 rows as the game has them, from DW5_TEXTURE_DUMP
// without the first 28 bytes). Prints 1 when the sheet is one of ours and was drawn. Build with the clang++ of the port:
// clang++ -std=c++23 -O2 -static -DXXH_INLINE_ALL -DUNICODE -Isheet_stub -I<texture folder> -I<rexglue-sdk/thirdparty/xxHash> sheet_test.cpp
//   <texture folder>/dw5_textures.cpp <texture folder>/dw5_icons.cpp -lgdiplus -lgdi32 -lole32
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "dw5_textures.h"
using namespace rex::graphics::dw5;
int main(int c,char**v){  // in w h out
  FILE*f=fopen(v[1],"rb");fseek(f,0,2);long n=ftell(f);rewind(f);std::vector<uint8_t>b(n);fread(b.data(),1,n,f);fclose(f);
  uint32_t w=atoi(v[2]),h=atoi(v[3]);
  bool r=OnTexture({w,h,20,0,1,w*4,(uint32_t)n,0},b.data());printf("%d\n",r);
  f=fopen(v[4],"wb");fwrite(b.data(),1,n,f);fclose(f);}
