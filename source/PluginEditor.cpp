// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Connect functions only. Pictured pixels only: pictured discs rotate, pictured
// thumb moves, pictured meter/button/ring pixels dim or brighten. Nothing drawn.
#include "PluginEditor.h"
#include <BinaryData.h>
#include <cmath>
#include "BlueprintV35.h"
using namespace juce;
static Image scaledCopy(const Image& src,float factor){
 Image out=src.createCopy();
 Image::BitmapData bm(out,Image::BitmapData::readWrite);
 for(int y=0;y<bm.height;y++) for(int x=0;x<bm.width;x++){
   auto c=bm.getPixelColour(x,y);
   bm.setPixelColour(x,y,Colour((uint8)jlimit(0,255,(int)(c.getRed()*factor)),
     (uint8)jlimit(0,255,(int)(c.getGreen()*factor)),
     (uint8)jlimit(0,255,(int)(c.getBlue()*factor))));
 }
 return out;
}
MasterAIEditor::MasterAIEditor(MasterAIProcessor& p):AudioProcessorEditor(p),proc(p){
 plate=ImageCache::getFromMemory(BinaryData::face_jpg,BinaryData::face_jpgSize);
 plateDim=scaledCopy(plate,0.45f); plateBright=scaledCopy(plate,1.35f);
 setResizable(true,true); setResizeLimits(672,378,2016,1134); setSize(1200,675);
 // Controls generated from the blueprint table: pictured positions
 // and defaults come from the same nodes the DSP reads. Nothing drawn.
 // Unpictured v3.5-only dials get no editor control (no drawing).
 for(auto& d : bp::kDials) if(d.pictured) {
   if(d.horizontal) addWidth(d.id); else addKnob(d.id,d.cx,d.cy,d.r); }
 for(auto& t : bp::kToggles) addBtn(t.id,t.x,t.y,t.w,t.h,t.picturedOn);
 resetBtn.setAlpha(0.f); addAndMakeVisible(resetBtn);
 resetBtn.onClick=[this]{ for(auto& d:bp::kDials){ auto* par=proc.apvts.getParameter(d.id);
   par->setValueNotifyingHost(par->convertTo0to1(par->getDefaultValue())); }
  for(auto& t:bp::kToggles){ auto* par=proc.apvts.getParameter(t.id);
   par->setValueNotifyingHost(par->convertTo0to1(par->getDefaultValue())); } };
 startTimerHz(15);
}
void MasterAIEditor::addKnob(const char* id,float cx,float cy,float r){
 auto c=std::make_unique<Ctl>(); c->cx=cx;c->cy=cy;c->r=r;
 c->s.setSliderStyle(Slider::RotaryVerticalDrag); c->s.setTextBoxStyle(Slider::NoTextBox,false,0,0);
 c->s.setAlpha(0.f); addAndMakeVisible(c->s);
 c->at=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(proc.apvts,id,c->s);
 auto* par=proc.apvts.getParameter(id);
 c->defNorm=(float)par->convertTo0to1(par->getDefaultValue());
 ctls.push_back(std::move(c));
}
void MasterAIEditor::addWidth(const char* id){
 auto c=std::make_unique<Ctl>(); c->cx=965;c->cy=527;c->r=12;c->horizontal=true;
 c->s.setSliderStyle(Slider::LinearHorizontal); c->s.setTextBoxStyle(Slider::NoTextBox,false,0,0);
 c->s.setAlpha(0.f); addAndMakeVisible(c->s);
 c->at=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(proc.apvts,id,c->s);
 auto* par=proc.apvts.getParameter(id);
 c->defNorm=(float)par->convertTo0to1(par->getDefaultValue());
 ctls.push_back(std::move(c));
}
void MasterAIEditor::addBtn(const char* id,float x,float y,float w,float h,bool picturedOn){
 auto b=std::make_unique<Btn>(); b->x=x;b->y=y;b->w=w;b->h=h;b->picturedOn=picturedOn;
 b->b.setAlpha(0.f); addAndMakeVisible(b->b);
 b->at=std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts,id,b->b);
 btns.push_back(std::move(b));
}
void MasterAIEditor::resized(){
 float sx=getWidth()/1344.f, sy=getHeight()/756.f;
 for(auto&c:ctls){
   if(c->horizontal) c->s.setBounds(Rectangle<float>(885*sx,512*sy,160*sx,30*sy).toNearestInt());
   else c->s.setBounds(Rectangle<float>((c->cx-c->r)*sx,(c->cy-c->r)*sy,2*c->r*sx,2*c->r*sy).toNearestInt());
 }
 resetBtn.setBounds(Rectangle<float>(1232*sx,92*sy,32*sx,32*sy).toNearestInt()); // pictured gear icon
 for(auto&b:btns) b->b.setBounds(Rectangle<float>(b->x*sx,b->y*sy,b->w*sx,b->h*sy).toNearestInt());
}
void MasterAIEditor::paint(Graphics& g){
 auto bounds=getLocalBounds().toFloat();
 float sx=getWidth()/1344.f, sy=getHeight()/756.f;
 g.drawImage(plate,bounds);
 auto drawClip=[&](const Image& img,Rectangle<float> clip){
   Graphics::ScopedSaveState ss(g);
   g.reduceClipRegion(Rectangle<int>((int)clip.getX(),(int)clip.getY(),
     (int)clip.getWidth()+1,(int)clip.getHeight()+1));
   g.drawImage(img,bounds);
 };
 // Buttons: pictured pixels dim/brighten when state leaves pictured state.
 for(auto&b:btns){
   bool on=b->b.getToggleState();
   if(on==b->picturedOn) continue;
   drawClip(on?plateBright:plateDim,
     Rectangle<float>(b->x*sx,b->y*sy,b->w*sx,b->h*sy));
 }
 // Knobs: rotate pictured inner disc pixels only.
 for(auto&c:ctls){
   if(c->horizontal) continue;
   float norm=(float)c->s.valueToProportionOfLength(c->s.getValue());
   float ang=(norm-c->defNorm)*4.712f;
   if(fabsf(ang)<0.001f) continue;
   float ir=c->r*0.65f;
   Rectangle<int> src((int)(c->cx-ir),(int)(c->cy-ir),(int)(2*ir),(int)(2*ir));
   Image disc=plate.getClippedImage(src);
   Graphics::ScopedSaveState ss(g);
   Path clip; clip.addEllipse((c->cx-ir)*sx,(c->cy-ir)*sy,2*ir*sx,2*ir*sy);
   g.reduceClipRegion(clip);
   g.addTransform(AffineTransform::rotation(ang,c->cx*sx,c->cy*sy));
   g.drawImage(disc,Rectangle<float>((c->cx-ir)*sx,(c->cy-ir)*sy,2*ir*sx,2*ir*sy));
 }
 // Width: pictured thumb pixels move along pictured track (885..1045, y527).
 // Pictured thumb sits at ~906; patch it with pictured track pixels first.
 for(auto&c:ctls) if(c->horizontal){
   float norm=(float)c->s.valueToProportionOfLength(c->s.getValue());
   float thumbCx=885.f+norm*160.f;
   if(fabsf(thumbCx-906.f)>1.f){
     Image trackPatch=plate.getClippedImage(Rectangle<int>(1020,515,18,24));
     g.drawImage(trackPatch,Rectangle<float>(897*sx,515*sy,18*sx,24*sy));
     Image thumb=plate.getClippedImage(Rectangle<int>(897,515,18,24));
     g.drawImage(thumb,Rectangle<float>((thumbCx-9)*sx,515*sy,18*sx,24*sy));
   }
 }
 // Meters: pictured bar pixels dim above level (pictured pixels only).
 auto meter=[&](float peak,float x0,float x1,float yTop,float yBot,float floorDb){
   float db=Decibels::gainToDecibels(jmax(peak,1e-6f));
   float frac=jlimit(0.f,1.f,(db-floorDb)/(0.f-floorDb));
   float fillY=yBot-frac*(yBot-yTop);
   if(fillY>yTop) drawClip(plateDim,
     Rectangle<float>(x0*sx,yTop*sy,(x1-x0)*sx,(fillY-yTop)*sy));
 };
 meter(proc.inPeak.load(),982,990,95,132,-36.f);    // pictured Input meter
 meter(proc.outPeak.load(),1104,1112,95,132,-36.f); // pictured Output meter
 meter(proc.outPeak.load(),1238,1248,478,582,-36.f); // pictured Limiter meter
 // Learning ring: pictured ring pixels dim past learned arc (78% pictured).
 { float frac=jlimit(0.f,1.f,proc.learned.load());
   if(frac<0.999f){ Graphics::ScopedSaveState ss(g);
     Path wedge; wedge.addPieSegment(665*sx,200*sy,110*sx,110*sy,
       -1.5708f+frac*6.2832f, 4.7124f, 0.72f);
     g.reduceClipRegion(wedge); g.drawImage(plateDim,bounds); } }

}
// DO NOT TOUCH
