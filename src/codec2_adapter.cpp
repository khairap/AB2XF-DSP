#include "ab2xf/codec2_adapter.hpp"
#ifdef AB2XF_WITH_CODEC2
#if __has_include(<codec2/codec2.h>)
#include <codec2/codec2.h>
#else
#include <codec2.h>
#endif
#include <stdexcept>
namespace ab2xf {
namespace {
int mode(unsigned rate){
    switch(rate){
        case 3200:return CODEC2_MODE_3200;
        case 2400:return CODEC2_MODE_2400;
        case 1300:return CODEC2_MODE_1300;
#ifdef CODEC2_MODE_700C
        case 700:return CODEC2_MODE_700C;
#endif
        default:throw std::invalid_argument("Unsupported Codec 2 mode");
    }
}
}
Codec2::Codec2(unsigned rate){
    const int m=mode(rate);
    encoder_=codec2_create(m); decoder_=codec2_create(m);
    if(!encoder_||!decoder_){
        if(encoder_) codec2_destroy(static_cast<CODEC2*>(encoder_));
        if(decoder_) codec2_destroy(static_cast<CODEC2*>(decoder_));
        throw std::runtime_error("Codec 2 initialization failed");
    }
    samples_=codec2_samples_per_frame(static_cast<CODEC2*>(encoder_));
    bits_=codec2_bits_per_frame(static_cast<CODEC2*>(encoder_));
}
Codec2::~Codec2(){
    codec2_destroy(static_cast<CODEC2*>(encoder_));
    codec2_destroy(static_cast<CODEC2*>(decoder_));
}
std::size_t Codec2::samples_per_frame() const noexcept{return samples_;}
std::size_t Codec2::bits_per_frame() const noexcept{return bits_;}
std::size_t Codec2::bytes_per_frame() const noexcept{return (bits_+7)/8;}
std::vector<std::uint8_t> Codec2::encode(std::span<const std::int16_t> pcm){
    if(pcm.size()!=samples_) throw std::invalid_argument("Incorrect PCM frame length");
    std::vector<short> input(pcm.begin(),pcm.end());
    std::vector<std::uint8_t> out(bytes_per_frame());
    codec2_encode(static_cast<CODEC2*>(encoder_),out.data(),input.data());
    return out;
}
std::vector<std::int16_t> Codec2::decode(std::span<const std::uint8_t> frame){
    if(frame.size()!=bytes_per_frame()) throw std::invalid_argument("Incorrect encoded frame length");
    std::vector<short> pcm(samples_);
    std::vector<std::uint8_t> bits(frame.begin(),frame.end());
    codec2_decode(static_cast<CODEC2*>(decoder_),pcm.data(),bits.data());
    return {pcm.begin(),pcm.end()};
}
}
#endif
