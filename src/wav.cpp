#include "ab2xf/wav.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
namespace ab2xf {
namespace {
uint32_t read_int(std::istream& in, unsigned n) {
    uint32_t x=0;
    for(unsigned i=0;i<n;++i) {
        const int b=in.get(); if(b==EOF) throw std::runtime_error("Truncated WAV");
        x|=static_cast<uint32_t>(b)<<(8*i);
    }
    return x;
}
void put_int(std::ostream& out,uint32_t x,unsigned n){
    for(unsigned i=0;i<n;++i) out.put(static_cast<char>((x>>(8*i))&255));
}
std::string tag(std::istream& in){
    std::array<char,4> b{};
    if(!in.read(b.data(),4)) throw std::runtime_error("Truncated WAV tag");
    return {b.data(),4};
}
}
Wave read_wav(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("Cannot open input WAV");
    if(tag(f)!="RIFF") throw std::runtime_error("Not a RIFF file");
    const auto riff=read_int(f,4);
    if(tag(f)!="WAVE" || riff<4) throw std::runtime_error("Not a WAVE file");
    f.seekg(0,std::ios::end);
    const auto end=f.tellg();
    if(end<0 || static_cast<uint64_t>(end)<uint64_t(riff)+8)
        throw std::runtime_error("Truncated RIFF");
    f.seekg(12);
    unsigned rate=0, channels=0, bits=0, format=0;
    std::streampos data_pos=-1;
    uint32_t data_size=0;
    while(static_cast<uint64_t>(f.tellg())+8<=uint64_t(riff)+8) {
        const auto id=tag(f); const auto size=read_int(f,4); const auto pos=f.tellg();
        const auto next=static_cast<uint64_t>(pos)+size+(size&1u);
        if(next>uint64_t(riff)+8) throw std::runtime_error("Invalid WAV chunk");
        if(id=="fmt ") {
            if(size<16) throw std::runtime_error("Short WAV fmt chunk");
            format=read_int(f,2); channels=read_int(f,2); rate=read_int(f,4);
            (void)read_int(f,4); (void)read_int(f,2); bits=read_int(f,2);
        } else if(id=="data" && data_pos==-1) { data_pos=pos; data_size=size; }
        f.seekg(static_cast<std::streamoff>(next));
    }
    if(format!=1 || channels!=1 || bits!=16 || !rate || data_pos==-1 || data_size%2)
        throw std::runtime_error("Expected mono PCM16 WAV");
    f.seekg(data_pos);
    Wave result{rate,{}}; result.samples.resize(data_size/2);
    for(auto& x:result.samples) {
        auto v=static_cast<int>(read_int(f,2)); if(v>=32768) v-=65536;
        x=static_cast<float>(v)/32768.0f;
    }
    return result;
}
void write_wav(const std::filesystem::path& path,unsigned rate,std::span<const float> audio){
    if(!rate || rate>std::numeric_limits<uint32_t>::max()/2 ||
        audio.size()>(std::numeric_limits<uint32_t>::max()-36)/2)
        throw std::invalid_argument("Invalid WAV dimensions");
    std::ofstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("Cannot create WAV");
    const auto bytes=static_cast<uint32_t>(audio.size()*2);
    f.write("RIFF",4);put_int(f,36+bytes,4);f.write("WAVEfmt ",8);put_int(f,16,4);
    put_int(f,1,2);put_int(f,1,2);put_int(f,rate,4);put_int(f,rate*2,4);
    put_int(f,2,2);put_int(f,16,2);f.write("data",4);put_int(f,bytes,4);
    for(float x:audio){
        const auto pcm=std::lround(std::clamp(std::isfinite(x)?x:0.0f,-1.0f,32767.0f/32768)*32768);
        put_int(f,static_cast<uint16_t>(pcm),2);
    }
    if(!f) throw std::runtime_error("WAV write failed");
}
}
