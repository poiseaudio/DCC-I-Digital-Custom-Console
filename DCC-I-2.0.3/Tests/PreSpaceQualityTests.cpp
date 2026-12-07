#include "../Source/PreSpaceFX.h"
#include <array>
#include <vector>
#include <iostream>
#include <numbers>
#include <cmath>
// Coherent steady-tone residual test (float audio, double internal DSP).
// Dynamic material is intentionally not claimed to have a universal THD bound.
int main() {
 for(double rate:{48000.,96000.}) for(double hz:{1000.,6000.,10000.}) for(int mode:{0,1,2})
 for(int choice=0;choice<(mode==2?7:1);++choice) {
  PreSpaceFX fx;PreSpaceFX::Settings s;s.open=true;s.filters=mode==1;s.deesser=mode==2;
  s.hpPreset=3;s.hpFrequency=200;s.lpPreset=6;s.lpFrequency=10000;s.hpSlope=s.lpSlope=48;
  s.ratio=mode==2?(choice<6?PreSpaceFX::ratios[static_cast<std::size_t>(choice)]:5.37f):4;
  s.knee=PreSpaceFX::defaultKnee(s.ratio);
  s.frequency=5000;s.threshold=-24;fx.setSettings(s);fx.prepare(rate);
  std::array<float,128> audio{};float* ptr[]{audio.data()};std::vector<double> rendered;rendered.reserve((int)rate);
  const int total=(int)rate*2;int absolute=0;
  while(absolute<total) {int n=std::min(128,total-absolute);for(int i=0;i<n;i++)audio[i]=(float)(.4*std::sin(2*std::numbers::pi*hz*(absolute+i)/rate));fx.process(ptr,1,n);
   for(int i=0;i<n;i++)if(absolute+i>=(int)rate)rendered.push_back(audio[i]);absolute+=n;}
  double sinSum=0,cosSum=0;
  for(std::size_t i=0;i<rendered.size();i++){double phase=2*std::numbers::pi*hz*i/rate;sinSum+=rendered[i]*std::sin(phase);cosSum+=rendered[i]*std::cos(phase);}
  double as=2*sinSum/rendered.size(),ac=2*cosSum/rendered.size(),residual=0;
  for(std::size_t i=0;i<rendered.size();i++){double phase=2*std::numbers::pi*hz*i/rate;double e=rendered[i]-as*std::sin(phase)-ac*std::cos(phase);residual+=e*e;}
  double rmsPower=(as*as+ac*ac)/2;double db=10*std::log10(std::max(1e-30,residual/rendered.size()/rmsPower));
  std::cout<<rate<<" Hz; tone "<<hz<<" Hz; "<<(mode==0?"inactive":mode==1?"linear filters":"de-esser")<<"; ratio "<<s.ratio<<" (0=INF); knee "<<s.knee<<" dB; residual relative to fitted fundamental "<<db<<" dB; output gain "<<10*std::log10(rmsPower/.08)<<" dB; GR "<<fx.gainReduction()<<" dB\n";
  if (! std::isfinite (db) || (mode != 2 && db > -115) || (mode == 2 && db > -80)) return 1;
 }
}
