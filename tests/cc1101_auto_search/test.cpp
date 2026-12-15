#include <cassert>
#include <cstdint>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include "presets.h"
#define T_EMBED_1101 1
constexpr int CC1101_SPI_MODULE=1;
struct Config { uint16_t bgColor=0, priColor=65535; } bruceConfig;
struct Pins { int rfModule=1; } bruceConfigPins;
int tftWidth=320, tftHeight=170;
enum Key { EscPress, SelPress };
struct String {
    std::string s;
    String(const char* x):s(x){}
    String(int x):s(std::to_string(x)){}
    String(float x,int places) {
        std::ostringstream o; o<<std::fixed<<std::setprecision(places)<<x; s=o.str();
    }
    String operator+(const String &b)const {return (s+b.s).c_str();}
};
std::string error;
void displayError(const String &s,bool) { error=s.s; }
struct Test {
    bool found=true, quiet=false, rescan=false, ready=false, rx=false;
    int opened=0, closed=0, readings=0, cancel=0, wait=0, selected=0;
    float f=0;
    std::vector<std::string> lines;
    std::vector<float> tunes;
} state;
struct Display {
    int size=1;
    void setTextSize(int s){size=s;}
    void drawString(const String &s,int x,int y,int) {
        assert(x+(int)s.s.size()*size*6<=tftWidth && y+8*size<=tftHeight);
        state.lines.push_back(s.s);
    }
    void fillScreen(int) {state.lines.clear();}
    void setTextDatum(int){}
    void setTextColor(int,int){}
    void drawFastHLine(int,int,int,int){}
    void fillRect(int x,int y,int w,int h,int){assert(x+w<=tftWidth && y+h<=tftHeight);}
    void drawPixel(int,int,int){}
} tft;
bool initRfModule(const std::string &mode,float f){
    assert(mode=="rx" && f==300 && !state.ready);
    ++state.opened; state.wait=0; state.rx=state.ready=state.found; return state.ready;
}
void deinitRfModule(){++state.closed;state.rx=state.ready=false;}
void setMHZ(float f){
    assert(state.ready && !state.rx);
    state.f=f;state.tunes.push_back(f);
}
struct CC {
    void setRxBW(int bw){assert(bw==200);}
    void setSidle(){state.rx=false;}
    void SetRx(){state.rx=true;}
    int getRssi(){
        assert(state.ready && state.rx);
        const int n=state.readings++;
        if (state.quiet || state.opened==2) return -103;
        if (state.f==300 && n%3==0) return -12; // lone glitch
        if (state.f==433.92f) return -61;
        if (state.f==315) return -65;
        if (state.f==928 && n>=4*55*3) return -37; // very last visit wins
        return -97;
    }
} ELECHOUSE_cc1101;
void delay(int ms){if(ms==15) ++state.wait;}
bool check(Key key){
    if(key==EscPress){
        if(state.cancel && state.readings>=state.cancel) return true;
        return state.closed && !state.ready && state.wait>=2;
    }
    return state.rescan && state.opened==1 && state.wait==1;
}
#include "rf_auto_search.cpp"
bool has(const std::string &s){
    for(const auto &row:state.lines) if(row.find(s)!=std::string::npos) return true;
    return false;
}
int main(){
    static_assert(presetCount==57,"Check preset count against Bruce 1.17");
    assert(medianOfThree(-5,-80,-79)==-79 && medianOfThree(-88,-70,-91)==-88);
    assert(!inBand(350) && !inBand(467.75f) && inBand(348) && inBand(928));
    Results tie; int best[3];
    tie.add(3,-65); tie.add(5,-65); tie.add(3,-75); tie.topThree(best);
    assert(best[0]==3 && best[1]==5 && best[2]==-1);
    rf_auto_search();
    assert(state.readings==825 && state.closed==1 && !state.ready);
    int idx=0;
    for(int pass=0;pass<5;++pass)
        for(float f:subghz_frequency_list)
            if(f!=350 && f!=467.75f) assert(state.tunes.at(idx++)==f);
    assert(idx==275 && state.tunes.size()==275);
    assert(has("1  928.000 MHz  -37 dBm") && has("2  433.920 MHz  -61 dBm")
        && has("3  315.000 MHz  -65 dBm"));
    for(auto &s:state.lines) std::cout<<s<<'\n';
    state=Test{};state.cancel=15;rf_auto_search();
    assert(!state.ready && state.closed==1 && state.readings==15 && !has("RESULT"));
    state=Test{};state.rescan=true;rf_auto_search();
    assert(state.opened==2 && state.closed==2 && state.readings==1650);
    assert(has("Weak peak") && has("1  300.000 MHz  -103 dBm") && !has("-37 dBm"));
    state=Test{};state.found=false;rf_auto_search();
    assert(error=="CC1101 not found" && !state.ready && !state.readings);
    state=Test{};bruceConfigPins.rfModule=0;rf_auto_search();
    assert(error=="Select CC1101 in RF Config" && !state.opened);
    std::cout<<"PASS: full sweep, late peak, glitch filtering, ties, weak readings, "
               "cancel, rescan, screen bounds, radio errors and cleanup.\n";
}
