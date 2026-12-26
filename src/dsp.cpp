#include "ab2xf/dsp.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace ab2xf {
namespace {
constexpr double pi = std::numbers::pi_v<double>;
constexpr double tau = 2 * pi;
double sinc(double x) { return std::abs(x) < 1e-12 ? 1.0 : std::sin(pi*x)/(pi*x); }
bool finite(double x) { return std::isfinite(x); }
void fft_in_place(std::vector<std::complex<double>>& a) noexcept {
    const auto n = a.size();
    for (std::size_t i=1,j=0; i<n; ++i) {
        auto bit=n>>1;
        for (; j&bit; bit>>=1) j^=bit;
        j^=bit;
        if(i<j) std::swap(a[i],a[j]);
    }
    for (std::size_t len=2; len<=n; len*=2) {
        const auto step=std::polar(1.0,-tau/static_cast<double>(len));
        for(std::size_t i=0;i<n;i+=len) {
            std::complex<double> w(1,0);
            for(std::size_t j=0;j<len/2;++j) {
                auto u=a[i+j],v=a[i+j+len/2]*w;
                a[i+j]=u+v; a[i+j+len/2]=u-v; w*=step;
            }
        }
    }
}
}

Receiver::Receiver(ReceiverConfig c): cfg_(c) {
    if(c.input_rate==0 || c.decimation==0 || c.input_rate%c.decimation ||
       c.fir_taps<31 || c.fir_taps>8191 || !(c.fir_taps&1) ||
       !finite(c.if_hz) || !finite(c.low_hz) || !finite(c.high_hz) ||
       !finite(c.cw_pitch_hz) || !finite(c.cw_bandwidth_hz) ||
       c.low_hz<0 || c.high_hz<=c.low_hz || c.cw_bandwidth_hz<=0 ||
       c.cw_pitch_hz<=c.cw_bandwidth_hz/2)
        throw std::invalid_argument("Invalid receiver configuration");
    double lo=0,hi=0;
    switch(c.mode) {
        case Mode::am: lo=-c.high_hz; hi=c.high_hz; break;
        case Mode::usb: lo=c.low_hz; hi=c.high_hz; break;
        case Mode::lsb: lo=-c.high_hz; hi=-c.low_hz; break;
        case Mode::cw: lo=-c.cw_bandwidth_hz/2; hi=-lo; break;
        default: throw std::invalid_argument("Invalid mode");
    }
    const double edge=std::max(std::abs(lo),std::abs(hi));
    if(edge>=audio_rate()/2.0 || c.if_hz-edge<=0 ||
       c.if_hz+edge>=c.input_rate/2.0 ||
       (c.mode==Mode::cw && c.cw_pitch_hz+edge>=audio_rate()/2.0))
        throw std::invalid_argument("Channel exceeds IF or output Nyquist limits");
    taps_.resize(c.fir_taps); history_.resize(c.fir_taps);
    const double center=(lo+hi)/2, bw=hi-lo;
    const int mid=static_cast<int>(c.fir_taps/2);
    double sum=0;
    for(unsigned i=0;i<c.fir_taps;++i) {
        const int k=static_cast<int>(i)-mid;
        const double window=0.42-0.5*std::cos(tau*i/(c.fir_taps-1))+
                                  0.08*std::cos(2*tau*i/(c.fir_taps-1));
        const double p=bw/c.input_rate*sinc(bw*k/c.input_rate)*window;
        taps_[i]=p*std::polar(1.0,tau*center*k/c.input_rate);
        sum+=p;
    }
    for(auto& t:taps_) t/=sum;
    nco_step_=-tau*c.if_hz/c.input_rate;
    dc_r_=std::exp(-tau*20/audio_rate());
}
unsigned Receiver::audio_rate() const noexcept { return cfg_.input_rate/cfg_.decimation; }
std::optional<float> Receiver::process(float x) noexcept {
    history_[head_]=2.0*static_cast<double>(x)*std::polar(1.0,nco_phase_);
    nco_phase_=std::remainder(nco_phase_+nco_step_,tau);
    const auto newest=head_;
    head_=(head_+1)%history_.size();
    if(++phase_count_!=cfg_.decimation) return std::nullopt;
    phase_count_=0;
    std::complex<double> z{};
    auto j=newest;
    for(auto t:taps_){
        z+=t*history_[j]; j=j==0?history_.size()-1:j-1;
    }
    double y=0;
    switch(cfg_.mode) {
        case Mode::am: {
            const double envelope=std::abs(z);
            y=envelope-dc_x_+dc_r_*dc_y_; dc_x_=envelope; dc_y_=y;
            break;
        }
        case Mode::usb: case Mode::lsb: y=z.real(); break;
        case Mode::cw:
            y=(z*std::polar(1.0,cw_phase_)).real();
            cw_phase_=std::remainder(cw_phase_+tau*cfg_.cw_pitch_hz/audio_rate(),tau);
            break;
    }
    return static_cast<float>(y);
}
void Receiver::process(std::span<const float> in,std::vector<float>& out) {
    for(float x:in) if(auto y=process(x)) out.push_back(*y);
}
void Receiver::reset() noexcept {
    std::fill(history_.begin(),history_.end(),std::complex<double>{});
    head_=phase_count_=0; nco_phase_=cw_phase_=dc_x_=dc_y_=0;
}

LmsDenoiser::LmsDenoiser(LmsConfig c):cfg_(c) {
    if(c.taps==0 || c.taps>2048 || c.delay==0 || c.delay>8192 ||
       !finite(c.step) || !finite(c.mix) || !finite(c.leakage) ||
       c.step<=0 || c.step>=2 || c.mix<0 || c.mix>1 || c.leakage<0 || c.leakage>=1)
        throw std::invalid_argument("Invalid LMS configuration");
    weights_.resize(c.taps); history_.resize(c.taps+c.delay);
}
float LmsDenoiser::process(float x) noexcept {
    history_[head_]=x;
    auto j=(head_+history_.size()-cfg_.delay)%history_.size();
    auto start=j;
    float y=0, norm=1e-6f;
    for(float w:weights_) {
        const auto u=history_[j]; y+=w*u; norm+=u*u;
        j=j==0?history_.size()-1:j-1;
    }
    const float gain=cfg_.step*(x-y)/norm;
    j=start;
    for(auto& w:weights_) {
        w=(1-cfg_.leakage)*w+gain*history_[j];
        j=j==0?history_.size()-1:j-1;
    }
    head_=(head_+1)%history_.size();
    return x+cfg_.mix*(y-x);
}
void LmsDenoiser::reset() noexcept {
    std::fill(weights_.begin(),weights_.end(),0);
    std::fill(history_.begin(),history_.end(),0); head_=0;
}

Notch::Notch(double fs,double f,double bw) { tune(fs,f,bw); }
void Notch::tune(double fs,double f,double bw) {
    if(!finite(fs)||!finite(f)||!finite(bw)||fs<=0||f<=0||f>=fs/2||bw<=0||bw>=fs/2)
        throw std::invalid_argument("Invalid notch frequency/bandwidth");
    const double w=tau*f/fs, q=f/bw, alpha=std::sin(w)/(2*q);
    const double a0=1+alpha;
    b0_=b2_=1/a0; b1_=a1_=-2*std::cos(w)/a0; a2_=(1-alpha)/a0;
}
float Notch::process(float x) noexcept {
    const double y=b0_*x+z1_;
    z1_=b1_*x-a1_*y+z2_; z2_=b2_*x-a2_*y;
    return static_cast<float>(y);
}
void Notch::reset() noexcept { z1_=z2_=0; }

AutoNotch::AutoNotch(NotchConfig c):cfg_(c) {
    if(c.sample_rate==0 || c.fft_size<256 || c.fft_size>65536 ||
       (c.fft_size&(c.fft_size-1)) || !c.max_notches || c.max_notches>32 ||
       !finite(c.min_hz)||!finite(c.max_hz)||!finite(c.bandwidth_hz)||
       !finite(c.threshold_db)||!finite(c.protected_hz)||!finite(c.protected_width_hz)||
       c.min_hz<=0 || c.max_hz<=c.min_hz || c.max_hz>=c.sample_rate/2.0 ||
       c.bandwidth_hz<=0 || c.bandwidth_hz>=c.sample_rate/2.0 ||
       c.threshold_db<0 || c.threshold_db>120 || c.protected_hz<0 ||
       c.protected_width_hz<0 || !c.acquire_frames || !c.release_frames)
        throw std::invalid_argument("Invalid automatic notch configuration");
    frame_.resize(c.fft_size); fft_.resize(c.fft_size); window_.resize(c.fft_size);
    power_.resize(c.fft_size/2+1); scratch_.resize(power_.size());
    tracks_.resize(c.max_notches); peaks_.reserve(power_.size());
    for(unsigned i=0;i<c.fft_size;++i)
        window_[i]=static_cast<float>(0.5-0.5*std::cos(tau*i/(c.fft_size-1)));
}
float AutoNotch::process(float x) noexcept {
    frame_[used_++]=x;
    if(used_==frame_.size()) { analyze(); used_=0; }
    const float slew=1.0f/(0.015f*cfg_.sample_rate);
    for(auto& t:tracks_) {
        if(t.active || t.wet>0) {
            t.wet=std::clamp(t.wet+(t.active?slew:-slew),0.0f,1.0f);
            const float y=t.filter.process(x);
            x+=t.wet*(y-x);
        }
        if(!t.active && t.wet==0 && t.misses>=cfg_.release_frames) t=Track{};
    }
    return x;
}
void AutoNotch::analyze() noexcept {
    const auto n=frame_.size();
    for(std::size_t i=0;i<n;++i) fft_[i]=frame_[i]*window_[i];
    fft_in_place(fft_);
    for(std::size_t i=0;i<power_.size();++i) power_[i]=static_cast<float>(std::norm(fft_[i]));
    const double bin=static_cast<double>(cfg_.sample_rate)/n;
    const auto lo=std::max<std::size_t>(1,static_cast<std::size_t>(std::ceil(cfg_.min_hz/bin)));
    const auto hi=std::min(power_.size()-2,static_cast<std::size_t>(std::floor(cfg_.max_hz/bin)));
    if(lo>hi) return;
    const auto count=hi-lo+1;
    std::copy_n(power_.begin()+lo,count,scratch_.begin());
    auto median=scratch_.begin()+count/2;
    std::nth_element(scratch_.begin(),median,scratch_.begin()+count);
    const double threshold=std::max<double>(*median,1e-10)*std::pow(10,cfg_.threshold_db/10);
    peaks_.clear();
    for(auto k=lo;k<=hi;++k) {
        if(power_[k]<threshold || power_[k]<=power_[k-1] || power_[k]<=power_[k+1]) continue;
        const double a=std::log(std::max(1e-20f,power_[k-1]));
        const double b=std::log(std::max(1e-20f,power_[k]));
        const double c=std::log(std::max(1e-20f,power_[k+1]));
        const double d=a-2*b+c;
        const double delta=std::abs(d)>1e-12?std::clamp(0.5*(a-c)/d,-0.5,0.5):0;
        const double hz=(k+delta)*bin;
        if(cfg_.protected_hz>0 && std::abs(hz-cfg_.protected_hz)<=cfg_.protected_width_hz/2) continue;
        if(hz<cfg_.min_hz || hz>cfg_.max_hz) continue;
        peaks_.push_back({hz,power_[k]});
    }
    std::sort(peaks_.begin(),peaks_.end(),[](auto a,auto b){return a.strength>b.strength;});
    for(auto& t:tracks_) t.seen=false;
    const double tol=std::max(bin*2,cfg_.bandwidth_hz/2);
    for(auto p:peaks_) {
        Track* match=nullptr; double best=tol;
        for(auto& t:tracks_) if(t.hits && !t.seen && t.misses<cfg_.release_frames) {
            double dist=std::abs(t.hz-p.hz);
            if(dist<best){best=dist;match=&t;}
        }
        if(!match) {
            bool nearby=false;
            for(auto& t:tracks_) if(t.hits && std::abs(t.hz-p.hz)<tol) nearby=true;
            if(nearby) continue;
            for(auto& t:tracks_) if(!t.hits && t.wet==0) {match=&t;break;}
        }
        if(!match) continue;
        auto& t=*match; t.seen=true; t.misses=0;
        t.hz=t.hits?0.4*t.hz+0.6*p.hz:p.hz;
        if(t.hits<cfg_.acquire_frames) ++t.hits;
        if(t.hits>=cfg_.acquire_frames) {
            if(!t.active) t.filter.reset();
            t.filter.tune(cfg_.sample_rate,t.hz,cfg_.bandwidth_hz);
            t.active=true;
        }
    }
    for(auto& t:tracks_) if(t.hits && !t.seen) {
        if(!t.active) { if(t.wet==0) t=Track{}; continue; }
        if(++t.misses>=cfg_.release_frames) t.active=false;
    }
}
void AutoNotch::reset() noexcept {
    used_=0; for(auto& t:tracks_) t=Track{};
}
std::vector<double> AutoNotch::active_frequencies() const {
    std::vector<double> result;
    for(auto& t:tracks_) if(t.active) result.push_back(t.hz);
    return result;
}
}
