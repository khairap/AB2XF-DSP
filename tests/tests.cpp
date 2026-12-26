#include "../apps/live_audio.hpp"
#include "ab2xf/audio_ring.hpp"
#include "ab2xf/dsp.hpp"
#include "ab2xf/wav.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <random>
#include <stdexcept>
#include <vector>
#ifdef AB2XF_WITH_CODEC2
#include "ab2xf/codec2_adapter.hpp"
#endif
using namespace ab2xf;
namespace {
constexpr double tau=2*std::numbers::pi_v<double>;
void check(bool ok,const char* name){if(!ok) throw std::runtime_error(name);}
double tone(std::span<const float> x,double f,unsigned rate,std::size_t skip=0){
    double re=0,im=0;
    for(std::size_t i=skip;i<x.size();++i){
        double p=tau*f*i/rate; re+=x[i]*std::cos(p);im+=x[i]*std::sin(p);
    }
    return 2*std::hypot(re,im)/(x.size()-skip);
}
void audio_ring_test(){
    AudioRing<4> ring;
    const float input[]{1,2,3,4,5};
    std::array<float,5> out{9,9,9,9,9};
    check(ring.read(out)==0 && out==std::array<float,5>{},"empty silence");
    check(ring.write(input)==4 && ring.write(input)==0,"ring full");
    check(ring.read(std::span(out).first(3))==3 &&
          out==std::array<float,5>{1,2,3,0,0},"partial read");
    check(ring.write(input)==3,"wrapped write");
    out.fill(9);
    check(ring.read(out)==4 && out==std::array<float,5>{4,1,2,3,0},
          "wrapped FIFO and underrun silence");
}
void live_test(){
    LiveAudio live(Mode::usb);
    std::array<float,512> input{}, output{};
    std::vector<float> audio;
    std::size_t dropped=0;
    for(unsigned b=0;b<100;++b){
        for(unsigned i=0;i<input.size();++i){
            double t=(b*input.size()+i)/48000.0;
            input[i]=0.4f*std::cos(tau*11900*t)+0.4f*std::cos(tau*9700*t);
        }
        check(live.exchange(input,output)==(b!=0),"live startup latency");
        if(!b) check(output==std::array<float,512>{},"silent startup");
        audio.insert(audio.end(),output.begin(),output.end());
        check(live.pump(dropped)==input.size() && !dropped,"live block transfer");
    }
    check(tone(audio,900,48000,3200)>0.09,"live USB tone");
    check(tone(audio,1300,48000,3200)<0.001,"live sideband rejection");
}
void receiver_test(){
    for(auto m:{Mode::usb,Mode::lsb,Mode::am,Mode::cw}){
        ReceiverConfig c; c.mode=m; Receiver r(c);
        std::vector<float> out;
        for(unsigned i=0;i<48000*2;++i){
            double t=double(i)/48000,x=0;
            if(m==Mode::usb||m==Mode::lsb){
                double sign=m==Mode::usb?1:-1;
                x=0.4*std::cos(tau*(11000+sign*900)*t)+0.4*std::cos(tau*(11000-sign*1300)*t);
            }else if(m==Mode::am) x=(0.4+0.2*std::cos(tau*900*t))*std::cos(tau*11000*t);
            else x=0.4*std::cos(tau*11000*t);
            if(auto y=r.process(static_cast<float>(x)))out.push_back(*y);
        }
        check(out.size()==24000,"decimation count");
        const auto wanted=tone(out,m==Mode::cw?700:900,12000,12000);
        check(wanted>(m==Mode::am?0.18:0.35),"wanted tone amplitude");
        if(m==Mode::usb||m==Mode::lsb)check(tone(out,1300,12000,12000)<0.004,"sideband rejection");
    }
}
void lms_test(){
    LmsConfig c;c.mix=1;LmsDenoiser l(c);
    std::mt19937 g(42);std::normal_distribution<float> n(0,0.3f);
    double e0=0,e1=0;
    for(unsigned i=0;i<24000;++i){
        float s=static_cast<float>(0.5*std::sin(tau*750*i/12000)),x=s+n(g),y=l.process(x);
        if(i>=12000){e0+=(x-s)*(x-s);e1+=(y-s)*(y-s);}
    }
    std::cout<<"LMS synthetic tone+noise improvement: "<<10*std::log10(e0/e1)<<" dB\n";
    check(e1<e0*0.55,"LMS error reduction");
}
void notch_test(){
    Notch n(12000,1000,25);
    std::vector<float> out;
    for(unsigned i=0;i<24000;++i)out.push_back(n.process(static_cast<float>(0.4*std::cos(tau*1000*i/12000)+0.3*std::cos(tau*1500*i/12000))));
    check(tone(out,1000,12000,12000)<0.0001,"manual notch rejection");
    check(tone(out,1500,12000,12000)>0.29,"manual notch passband");
}
void auto_test(){
    NotchConfig c;c.protected_hz=700;c.protected_width_hz=120;
    AutoNotch a(c);
    std::mt19937 g(123);std::normal_distribution<float> n(0,0.02f);
    std::vector<float> out;
    for(unsigned i=0;i<12000*5;++i){
        float x=static_cast<float>(0.2*std::cos(tau*700*i/12000)+
                       0.3*std::cos(tau*1051*i/12000)+
                       0.25*std::cos(tau*1879*i/12000))+n(g);
        out.push_back(a.process(x));
    }
    const auto x=tone(out,1051,12000,48000),y=tone(out,1879,12000,48000);
    std::cout<<"Automatic notch attenuation: "<<20*std::log10(0.3/x)<<", "<<20*std::log10(0.25/y)<<" dB\n";
    check(x<0.02&&y<0.02,"two automatic notches");
    check(tone(out,700,12000,48000)>0.18,"protected tone");
    check(a.active_frequencies().size()>=2,"active tracks");
    for(unsigned i=0;i<12000*3;++i)(void)a.process(n(g));
    check(a.active_frequencies().empty(),"release stale notches");
}
void wav_test(){
    auto p=std::filesystem::temp_directory_path()/"ab2xf_dsp_test_pcm16.wav";
    std::vector<float> x{-1,-0.5f,0,0.5f,0.99f};write_wav(p,12000,x);auto y=read_wav(p);
    std::filesystem::remove(p);check(y.sample_rate==12000&&y.samples.size()==x.size(),"WAV metadata");
    for(std::size_t i=0;i<x.size();++i)check(std::abs(x[i]-y.samples[i])<0.00004,"WAV samples");
}
}
int main(){
    try{
        audio_ring_test();
        live_test();
        receiver_test();lms_test();notch_test();auto_test();wav_test();
#ifdef AB2XF_WITH_CODEC2
        Codec2 c(1300);std::vector<std::int16_t> silence(c.samples_per_frame());
        auto bits=c.encode(silence);check(bits.size()==c.bytes_per_frame(),"Codec2 encoded length");
        check(c.decode(bits).size()==silence.size(),"Codec2 decoded length");
#endif
        std::cout<<"All DSP tests passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
