// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "../source/PluginProcessor.h"
#include <cstdio>
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI init;
 SlicerProcessor p(false); p.prepareToPlay(44100,512);
 juce::String mode=argc>1?argv[1]:"zero";
 juce::String out=argc>2?argv[2]:"capture.png";
 int w=840,h=525;
 if(mode=="min"){w=672;h=420;}
 if(mode=="max"){w=1050;h=656;}
 if(mode=="learned"||mode=="wordlock"){
  p.grid[0].store(1); p.grid[1].store(2); p.grid[2].store(3);
  p.gridCount.store(3); p.lockLearn();}
 if(mode=="wordlock"){p.markGridIndex(0,0); p.markGridIndex(1,2); p.markGridIndex(2,5);}
 if(mode.startsWith("knobs")){
  // Judge captures for the pictured knob scale: min / pictured defaults /
  // max, set through the real parameters so the pictured disc agrees.
  float n=mode=="knobs-min"?0.f:(mode=="knobs-max"?1.f:-1.f);
  if(n>=0.f)for(auto id:{"rate","repeats","mix","length","decay","output"})
   if(auto*param=dynamic_cast<juce::RangedAudioParameter*>(
       p.apvts.getParameter(id)))param->setValueNotifyingHost(n);}
 if(mode=="preset"){ if(auto*pr=p.apvts.getParameter("preset"))pr->setValueNotifyingHost(2.f/3.f);
  if(auto*pr=p.apvts.getParameter("auto"))pr->setValueNotifyingHost(1.f); }
 std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
 ed->setSize(w,h);
 if(mode=="teach"){ if(auto*pr=p.apvts.getParameter("teachOpen"))pr->setValueNotifyingHost(1.f); }
 juce::Image img=ed->createComponentSnapshot(ed->getLocalBounds());
 juce::File f=juce::File::getCurrentWorkingDirectory().getChildFile(out);
 f.getParentDirectory().createDirectory();
 f.deleteFile(); // FileOutputStream appends: stale PNG would shadow the new one
 juce::FileOutputStream os(f);
 if(!os.openedOk()){std::printf("CAPTURE FAIL cannot write %s\n",out.toRawUTF8());return 1;}
 juce::PNGImageFormat png;
 if(!png.writeImageToStream(img,os)){
  std::printf("CAPTURE FAIL png write %s\n",out.toRawUTF8()); return 1;}
 os.flush();
 std::printf("%s %dx%d marks=%d learned=%d\n",mode.toRawUTF8(),w,h,
  p.markCount.load(),int(p.learned.load()));
 return 0;}
// DO NOT TOUCH
