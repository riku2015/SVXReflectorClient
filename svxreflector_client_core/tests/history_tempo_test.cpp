#include "history_tempo.hpp"
#include "sonic.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using voice_history_detail::TempoProcessor;
static void check(bool ok, const char* msg) { if (!ok) throw std::runtime_error(msg); }
static std::vector<int16_t> render(double speed, int hz) {
  TempoProcessor p; check(p.setSpeed(speed), "speed");
  constexpr int n = 48000 * 2;
  std::vector<int16_t> x(n);
  for (int i=0;i<n;++i) x[i]=static_cast<int16_t>(12000*std::sin(2*3.141592653589793*hz*i/48000));
  uint32_t r=1234567;
  for (size_t at=0;at<x.size();) { r=r*1664525+1013904223; size_t chunk=1+(r%1700); chunk=std::min(chunk,x.size()-at); check(p.push(x.data()+at,chunk),"push"); at+=chunk; }
  check(p.finish(),"finish"); check(p.finish(),"repeat finish");
  std::vector<int16_t> y(p.available()); check(p.read(y.data(),y.size())==y.size(),"read");
  return y;
}
static std::vector<int16_t> transition(bool oracleMode, double firstSpeed) {
  std::vector<int16_t> a(1200), b(9000);
  for(size_t i=0;i<a.size();++i) a[i]=static_cast<int16_t>(9000*std::sin(2*3.141592653589793*180*i/48000));
  for(size_t i=0;i<b.size();++i) b[i]=static_cast<int16_t>(9000*std::sin(2*3.141592653589793*260*(i+a.size())/48000));
  if (!oracleMode) {
    TempoProcessor p; check(p.setSpeed(firstSpeed),"transition speed A");
    check(p.push(a.data(),a.size()),"transition input A");
    check(p.setSpeed(1.0),"transition speed 1x"); check(p.push(b.data(),b.size()),"transition input B");
    check(p.finish(),"transition finish");
    std::vector<int16_t> result(p.available()); check(p.read(result.data(),result.size())==result.size(),"transition read"); return result;
  }
  sonicStream s=sonicCreateStream(48000,1); check(s!=nullptr,"oracle create");
  sonicSetPitch(s,1); sonicSetRate(s,1); sonicSetSpeed(s,static_cast<float>(firstSpeed));
  check(sonicWriteShortToStream(s,a.data(),static_cast<int>(a.size())),"oracle input A");
  sonicSetSpeed(s,1); check(sonicWriteShortToStream(s,b.data(),static_cast<int>(b.size())),"oracle input B");
  check(sonicFlushStream(s),"oracle transition flush");
  std::vector<int16_t> result(static_cast<size_t>(sonicSamplesAvailable(s)));
  const int n=sonicReadShortFromStream(s,result.data(),static_cast<int>(result.size()));
  check(n==static_cast<int>(result.size()),"oracle transition drain"); sonicDestroyStream(s); return result;
}
static double toneFrequency(const std::vector<int16_t>& x, int expectedHz) {
  const size_t begin=std::min<size_t>(4000,x.size()/4), len=std::min<size_t>(12000,x.size()-begin);
  const size_t minLag=static_cast<size_t>(48000/(expectedHz*1.2));
  const size_t maxLag=static_cast<size_t>(48000/(expectedHz*0.8));
  double best=-2; size_t lagbest=0;
  for(size_t lag=minLag;lag<=maxLag;++lag){ double a=0,b=0; for(size_t i=begin;i+lag<begin+len;++i){a+=double(x[i])*x[i+lag]; b+=double(x[i])*x[i];} double c=b? a/b:0; if(c>best){best=c;lagbest=lag;} }
  return 48000.0/lagbest;
}
static std::size_t renderStreamingBlocks(double speed, int seconds) {
  TempoProcessor processor;
  check(processor.setSpeed(speed), "long-stream speed");
  std::vector<int16_t> input(4800);
  std::vector<int16_t> output(8192);
  std::size_t outputSamples = 0;
  for (int second = 0; second < seconds; ++second) {
    for (int block = 0; block < 10; ++block) {
      for (std::size_t i = 0; i < input.size(); ++i) {
        const auto sample = static_cast<std::size_t>(second * 48000 + block * 4800) + i;
        input[i] = static_cast<int16_t>(10000 * std::sin(2 * 3.141592653589793 * 220 * sample / 48000));
      }
      check(processor.push(input.data(), input.size()), "long-stream push");
      for (;;) {
        const auto ready = processor.available();
        if (ready == 0) break;
        const auto count = processor.read(output.data(), std::min(output.size(), ready));
        check(count > 0, "long-stream drain");
        outputSamples += count;
      }
    }
  }
  check(processor.finish(), "long-stream finish");
  for (;;) {
    const auto ready = processor.available();
    if (ready == 0) break;
    const auto count = processor.read(output.data(), std::min(output.size(), ready));
    check(count > 0, "long-stream tail drain");
    outputSamples += count;
  }
  check(!processor.error(), "long-stream processor error");
  return outputSamples;
}

int main(){
 try {
  TempoProcessor speedValidation;
  check(!speedValidation.validSpeed(1.25),"unsupported speed");
  for(double s:{0.75,1.0,1.5,2.0}) {
    auto y=render(s,200); double duration=double(y.size())/48000;
    if (std::abs(duration*s-2.0)>=0.18) {
      sonicStream oracle=sonicCreateStream(48000,1);
      sonicSetPitch(oracle,1.0f); sonicSetRate(oracle,1.0f); sonicSetSpeed(oracle,static_cast<float>(s));
      std::vector<int16_t> src(96000); for(size_t i=0;i<src.size();++i) src[i]=static_cast<int16_t>(12000*std::sin(2*3.141592653589793*200*i/48000));
      check(sonicWriteShortToStream(oracle,src.data(),static_cast<int>(src.size())),"oracle push");
      check(sonicFlushStream(oracle),"oracle flush");
      const int expected=sonicSamplesAvailable(oracle);
      std::vector<int16_t> oracle_out(static_cast<size_t>(expected));
      const int actual=sonicReadShortFromStream(oracle,oracle_out.data(),expected);
      std::cerr << "duration ratio failure speed=" << s << " input_length=" << src.size() << " chunk_size=random[1,1700] expected_output=" << expected << " actual_output=" << y.size() << " expected_duration=" << (double(expected)/48000.0) << " actual_duration=" << duration << " oracle_read=" << actual << '\n';
      sonicDestroyStream(oracle);
      throw std::runtime_error("duration ratio");
    }
    const double f0=toneFrequency(y,200);
    check(f0>180 && f0<220,"200 Hz pitch changed");
    const auto reference=render(s,1000);
    const double f1k=toneFrequency(reference,1000);
    check(f1k>900 && f1k<1100,"1 kHz pitch changed");
  }
  TempoProcessor p; std::vector<int16_t> shortdata={1,2,3,4,5}; check(p.push(shortdata.data(),shortdata.size()),"1x push");
  int16_t out[8]{}; check(p.read(out,8)==5,"1x read"); for(int i=0;i<5;++i)check(out[i]==shortdata[i],"1x exact");
  p.reset(); check(p.available()==0 && !p.error(),"reset"); check(p.push(nullptr,0),"empty push"); check(p.finish(),"empty eof");
  p.reset(); check(p.setSpeed(1.5),"change start"); std::vector<int16_t> sig(9600,1200); check(p.push(sig.data(),sig.size()),"change data"); check(p.setSpeed(2.0),"midstream speed"); check(p.push(sig.data(),sig.size()),"second segment"); check(p.finish(),"tail");
  std::vector<int16_t> drained(p.available()); check(p.read(drained.data(),drained.size())==drained.size(),"drain");
  for (double firstSpeed : {2.0,0.75}) {
    const auto wrapped=transition(false,firstSpeed), oracle=transition(true,firstSpeed);
    check(wrapped==oracle, firstSpeed==2.0 ? "2x to 1x output differs from Sonic oracle" : ".75x to 1x output differs from Sonic oracle");
  }
  check(p.setSpeed(0.75),"speed after EOF accepted");
  check(p.available()==0,"EOF speed change preserves drained output");
  for (double speed : {0.75, 1.0, 1.5, 2.0}) {
    const std::size_t outputSamples = renderStreamingBlocks(speed, 60);
    const double expectedSeconds = 60.0 / speed;
    const double actualSeconds = static_cast<double>(outputSamples) / 48000.0;
    check(std::abs(actualSeconds - expectedSeconds) < 1.5,
          "60-second chunked stream duration drifted from selected tempo");
  }
  p.stop(); check(p.available()==0,"stop clears");
  std::cout << "History tempo regression passed.\n"; return 0;
 } catch(const std::exception& e){ std::cerr<<e.what()<<'\n'; return 1; }
}
