#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace animelogon::skinimage {
// Fixed premultiplied BGRA runs. Lock-screen rendering never opens an image decoder.
constexpr size_t kMaxEncoded = 49152;
inline int Digit(wchar_t c) {
    if(c>=L'0'&&c<=L'9')return c-L'0';
    if(c>=L'A'&&c<=L'F')return c-L'A'+10;
    if(c>=L'a'&&c<=L'f')return c-L'a'+10;
    return -1;
}
inline bool Decode(std::wstring_view data, unsigned width, unsigned height, std::vector<uint8_t> *out) {
    out->clear();
    if(!width||!height||width>512||height>512||data.empty()||data.size()>kMaxEncoded||data.size()%12)return false;
    const size_t bytes=size_t(width)*height*4;
    for(size_t at=0;at<data.size();at+=12){
        unsigned count=0;
        for(size_t k=0;k<4;++k){const int d=Digit(data[at+k]);if(d<0)return false;count=count*16+d;}
        if(!count||count>(bytes-out->size())/4)return false;
        uint8_t pixel[4]{};
        for(size_t k=0;k<4;++k){const int a=Digit(data[at+4+k*2]),b=Digit(data[at+5+k*2]);if(a<0||b<0)return false;pixel[k]=(uint8_t)(a*16+b);}
        if(pixel[0]>pixel[3]||pixel[1]>pixel[3]||pixel[2]>pixel[3])return false;
        for(unsigned k=0;k<count;++k)out->insert(out->end(),pixel,pixel+4);
    }
    return out->size()==bytes;
}
inline std::wstring Encode(const std::vector<uint8_t> &pixels) {
    if(pixels.empty()||pixels.size()%4)return {};
    constexpr wchar_t hex[]=L"0123456789ABCDEF";
    std::wstring encoded;
    for(size_t at=0;at<pixels.size();){
        unsigned count=1;
        while(count<65535&&at+size_t(count)*4<pixels.size()){
            bool same=true;
            for(size_t k=0;k<4;++k)if(pixels[at+k]!=pixels[at+size_t(count)*4+k])same=false;
            if(!same)break;
            ++count;
        }
        for(int shift=12;shift>=0;shift-=4)encoded+=hex[(count>>shift)&15];
        for(size_t k=0;k<4;++k){encoded+=hex[pixels[at+k]>>4];encoded+=hex[pixels[at+k]&15];}
        if(encoded.size()>kMaxEncoded)return {};
        at+=size_t(count)*4;
    }
    return encoded;
}
}
