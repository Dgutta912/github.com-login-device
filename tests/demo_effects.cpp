// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
// Offline demo: every pictured effect button through the REAL processor.
// Vocal-like centre word + stereo side beat (side stays dry except
// THROWBACK ping-pong, whose vocal echo pans L/R by design).
// Labelled offline: not the packaged Mac binary, LUNA ear decides.
#include "../source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
#include <vector>
struct FakeHead:public juce::AudioPlayHead{
 double pos=0.0; bool playing=true;
 juce::Optional<PositionInfo> getPosition() const override{
  PositionInfo info; info.setTimeInSeconds(pos); info.setIsPlaying(playing);
  return info;}};
static void setParam(SlicerProcessor&p,const char*id,float v){
 auto*param=dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id));
 if(param!=nullptr)param->setValueNotifyingHost(param->convertTo0to1(v));}
static float inputSample(double t,int ch){
 // centre vocal word 0.30-0.95s: harmonic stack, syllable envelope
 float mid=0.f;
 if(t>=0.30&&t<0.95){
  double lt=t-0.30;
  double f0=165.0+35.0*std::sin(6.2831853*2.0*lt);
  double env=std::min(1.0,lt/0.03)*std::min(1.0,(0.65-lt)/0.08);
  env*=0.75+0.25*std::sin(6.2831853*5.0*lt);
  double ph=6.2831853*f0*lt;
  mid=float(env*(0.42*std::sin(ph)+0.22*std::sin(2*ph)+0.12*std::sin(3*ph)
                 +0.06*std::sin(4.7*ph)));}
 // side beat: opposite-phase pulses, must pass dry untouched
 double beatPhase=std::fmod(t,0.5);
 float side=beatPhase<0.09?float(0.28*std::sin(6.2831853*110.0*t)
                                   *std::exp(-beatPhase*28.0)):0.f;
 return mid+(ch? -side:side);}
static bool writeWav(const juce::File&f,const std::vector<std::array<float,2>>&o){
 f.getParentDirectory().createDirectory(); f.deleteFile();
 juce::FileOutputStream os(f); if(!os.openedOk())return false;
 int n=int(o.size()), dataBytes=n*4;
 auto w32=[&](juce::uint32 v){os.writeInt(int(v));};
 auto w16=[&](int v){os.writeShort(short(v));};
 os.write("RIFF",4); w32(juce::uint32(36+dataBytes)); os.write("WAVEfmt ",8);
 w32(16); w16(1); w16(2); w32(44100); w32(44100*4); w16(4); w16(16);
 os.write("data",4); w32(juce::uint32(dataBytes));
 for(auto&s:o)for(int c=0;c<2;c++)
  w16(int(juce::jlimit(-1.f,1.f,s[size_t(c)])*32767.f));
 os.flush(); return true;}
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init;
 juce::File outDir=juce::File::getCurrentWorkingDirectory()
  .getChildFile(argc>1?argv[1]:"proof/demo");
 static const char* names[21]={"REVERSE","STUTTER","TAPE","DEMON","ANGEL",
  "DOUBLE","PHONE","RISE","CHOP","FREEZE","WARP","RAT-TAT","DOUBLE",
  "THROWBACK","TIN CAN","REEL SLOW","HALO","BASEMENT","WIPE","SOLO","AUTO"};
 static const int order[21]={2,13,9,3,5,1,14,7,0,15,16,17,1,6,18,10,11,12,8,4,19};
 std::vector<std::array<float,2>> all;
 auto render=[&](int move){
  SlicerProcessor p(false); p.prepareToPlay(44100,512);
  FakeHead head; p.setPlayHead(&head);
  setParam(p,"mix",80.f); setParam(p,"length",250.f);
  setParam(p,"decay",85.f); setParam(p,"repeats",2.f);
  if(move>=0)p.addMarkAt(0.30,move);
  std::vector<std::array<float,2>> out;
  int total=int(2.6*44100);
  for(int at=0;at<total;at+=512){
   juce::AudioBuffer<float>buf(2,512); juce::MidiBuffer midi;
   for(int i=0;i<512;i++){double t=double(at+i)/44100.0;
    buf.setSample(0,i,inputSample(t,0)); buf.setSample(1,i,inputSample(t,1));}
   head.pos=double(at)/44100.0; p.processBlock(buf,midi);
   for(int i=0;i<512;i++)out.push_back({buf.getSample(0,i),buf.getSample(1,i)});}
  p.setPlayHead(nullptr); return out;};
 auto dry=render(-1);
 writeWav(outDir.getChildFile("00-dry.wav"),dry);
 all.insert(all.end(),dry.begin(),dry.end());
 for(int i=0;i<21;i++){
  auto out=render(order[i]==8?-1:order[i]); // WIPE erases: demo = dry word
  juce::String fn=juce::String(i+1).paddedLeft('0',2)+"-"
   +juce::String(names[i]).toLowerCase().replaceCharacter(' ','-')+".wav";
  if(!writeWav(outDir.getChildFile(fn),out)){std::printf("FAIL %s\n",fn.toRawUTF8());return 1;}
  double diff=0,sideDiff=0;
  for(size_t k=0;k<out.size();k++){
   double d=out[k][0]-dry[k][0]; diff+=d*d;
   double sd=(out[k][0]-out[k][1])-(dry[k][0]-dry[k][1]); sideDiff+=sd*sd;}
  std::printf("DEMO %-10s move=%2d diffRMS=%.4f sideDiffRMS=%.6f\n",names[i],
   order[i],std::sqrt(diff/double(out.size())),
   std::sqrt(sideDiff/double(out.size())));
  all.insert(all.end(),out.begin(),out.end());}
 writeWav(outDir.getChildFile("22-all-pictured-buttons.wav"),all);
 std::printf("DEMOS DONE offline, pictured order, side beat dry except THROWBACK ping-pong\n");
 return 0;}
// DO NOT TOUCH
