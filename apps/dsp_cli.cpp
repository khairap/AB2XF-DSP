#include "ab2xf/dsp.hpp"
#include "ab2xf/wav.hpp"
#include <cmath>
#include <iostream>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
using namespace ab2xf;
namespace {
void usage(){
    std::cout<<"ab2xf_cli synth IF.wav\n"
        <<"ab2xf_cli rx IF.wav audio.wav [am|usb|lsb|cw] [--if HZ] [--lms] [--notch] [--protect HZ]\n"
        <<"ab2xf_cli audio input.wav output.wav [--lms] [--notch] [--protect HZ]\n"
        <<"Input: mono PCM16 WAV. rx uses input_rate/4, normally 48k -> 12k.\n";
}
Mode mode(std::string_view m){
    if(m=="am") return Mode::am;
    if(m=="usb") return Mode::usb;
    if(m=="lsb") return Mode::lsb;
    if(m=="cw") return Mode::cw;
    throw std::invalid_argument("Unknown demodulator mode");
}
}
int main(int argc,char** argv){
    try {
        if(argc<2 || std::string_view(argv[1])=="--help"){usage();return 0;}
        const std::string cmd=argv[1];
        if(cmd=="synth" && argc==3){
            constexpr unsigned fs=48000;
            std::vector<float> x(fs*5);
            std::mt19937 gen(42);std::normal_distribution<float> noise(0,0.06f);
            // Test waveform: tone in USB plus two persistent interferers and noise.
            for(std::size_t i=0;i<x.size();++i){
                const double t=double(i)/fs, p=2*std::numbers::pi_v<double>*t;
                const double envelope=0.45+0.45*std::sin(p*3);
                x[i]=static_cast<float>(0.24*envelope*std::cos(p*11700)
                    +0.14*std::cos(p*12050)+0.12*std::cos(p*12880))+noise(gen);
            }
            write_wav(argv[2],fs,x); return 0;
        }
        if((cmd!="rx" && cmd!="audio") || argc<4) {usage();return 2;}
        auto wave=read_wav(argv[2]); ReceiverConfig cfg; cfg.input_rate=wave.sample_rate;
        bool lms=false,notch=false,mode_set=false;
        double protect=0;
        for(int i=4;i<argc;++i) {
            std::string_view a=argv[i];
            if(a=="--lms") lms=true;
            else if(a=="--notch") notch=true;
            else if(a=="--if" && cmd=="rx" && i+1<argc){
                std::size_t end=0; std::string value=argv[++i];
                cfg.if_hz=std::stod(value,&end);
                if(end!=value.size()) throw std::invalid_argument("Invalid IF frequency");
            } else if(a=="--protect" && i+1<argc) {
                std::size_t end=0; std::string value=argv[++i];
                protect=std::stod(value,&end);
                if(end!=value.size() || !std::isfinite(protect) || protect<=0)
                    throw std::invalid_argument("Invalid protected frequency");
            } else if(cmd=="rx"&&!mode_set){cfg.mode=mode(a);mode_set=true;}
            else throw std::invalid_argument("Unknown option: "+std::string(a));
        }
        if(cmd=="rx"&&cfg.mode==Mode::cw&&notch)
            throw std::invalid_argument("Automatic notch is disabled for CW in this demo");
        auto rate=wave.sample_rate;
        std::vector<float> audio;
        if(cmd=="rx"){
            Receiver r(cfg); rate=r.audio_rate();
            audio.reserve(wave.samples.size()/cfg.decimation);r.process(wave.samples,audio);
        } else audio=std::move(wave.samples);
        LmsDenoiser denoiser;
        NotchConfig nc; nc.sample_rate=rate; nc.max_hz=std::min(3200.0,rate/2.0-100);
        if(notch){
            nc.protected_hz=protect; nc.protected_width_hz=120;
            AutoNotch an(nc);
            for(auto& x:audio) x=an.process(x);
            std::cout<<"Active notch frequencies:";
            for(auto f:an.active_frequencies()) std::cout<<" "<<f;
            std::cout<<" Hz\n";
        }
        if(lms) for(auto& x:audio) x=denoiser.process(x);
        write_wav(argv[3],rate,audio);
        std::cout<<"Wrote "<<audio.size()<<" samples at "<<rate<<" Hz\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<'\n';return 1;}
}
