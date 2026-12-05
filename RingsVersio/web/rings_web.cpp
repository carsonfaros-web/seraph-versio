// WebAssembly entry points for the browser demo: the firmware's own panel.h and Rings DSP.
#include "panel.h"

#ifndef NATIVE
extern "C" {
void* memset(void* d, int c, size_t n) { unsigned char* p = (unsigned char*)d; while(n--) *p++ = (unsigned char)c; return d; }
void* memcpy(void* d, const void* s, size_t n) { unsigned char* p = (unsigned char*)d; const unsigned char* q = (const unsigned char*)s; while(n--) *p++ = *q++; return d; }
void* memmove(void* d, const void* s, size_t n) {
  unsigned char* p = (unsigned char*)d; const unsigned char* q = (const unsigned char*)s;
  if(p < q) while(n--) *p++ = *q++; else { p += n; q += n; while(n--) *--p = *--q; } return d; }
}
#endif

static uint16_t    gRev[32768];
static rv::Panel   gP;
static rv::PanelIn gIn;
static float       gInBuf[4096], gL[4096], gR[4096];
static int         gStrums = 0;

extern "C" {
__attribute__((export_name("init"))) void init()
{
  for(int i = 0; i < 7; i++) gIn.knob[i] = 0.5f;
  gIn.sw[0] = 0; gIn.sw[1] = 1; gIn.strum = false;
  gP.Init(gRev);
}
__attribute__((export_name("set_knob"))) void set_knob(int i, float v) { if(i >= 0 && i < 7) gIn.knob[i] = v; }
__attribute__((export_name("set_switch"))) void set_switch(int i, int p) { if(i >= 0 && i < 2) gIn.sw[i] = p; }
__attribute__((export_name("strum"))) void strum() { gIn.strum = true; }
__attribute__((export_name("in_ptr"))) float* in_ptr() { return gInBuf; }
__attribute__((export_name("l_ptr"))) float* l_ptr() { return gL; }
__attribute__((export_name("r_ptr"))) float* r_ptr() { return gR; }
__attribute__((export_name("model"))) int model() { return gP.model(); }
__attribute__((export_name("polyphony"))) int polyphony() { return gP.polyphony(); }
__attribute__((export_name("chord"))) int chord() { return gP.chord(); }
__attribute__((export_name("silk"))) int silk() { return gP.silk() ? 1 : 0; }
__attribute__((export_name("space"))) float space() { return gP.space(); }
__attribute__((export_name("shape"))) float shape() { return gP.shape(); }
__attribute__((export_name("take_strums"))) int take_strums() { int s = gStrums; gStrums = 0; return s; }
// renders n samples (n <= 4096) from in_ptr() into l_ptr()/r_ptr(), in Rings' 24-sample blocks
__attribute__((export_name("render"))) void render(int n)
{
  int done = 0;
  while(done < n)
  {
    int k = n - done > 24 ? 24 : n - done;
    gP.Update(gIn);
    gIn.strum = false;
    gP.Process(gInBuf + done, gL + done, gR + done, (size_t)k);
    if(gP.TakeStrum()) gStrums++;
    done += k;
  }
}
}
