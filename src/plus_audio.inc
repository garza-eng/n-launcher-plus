// SPDX-License-Identifier: GPL-2.0-or-later
// Frontend-only output. Optional user startup clip is read once, before playback.
namespace plus_audio {
using Cue=nlauncher::Menu::Cue;
#if __has_include(<switch/services/audout.h>)
#include "plus_pcm.inc"
struct Clip {const short* samples; unsigned length;};
template<unsigned N> constexpr Clip clip(const short (&data)[N]){return {data,N};}
constexpr Clip clips[]={clip(pcmMove),clip(pcmSelect),clip(pcmBack),clip(pcmTab),clip(pcmFavorite),clip(pcmError)};
constexpr unsigned chunk=1024, snap_at=485*48;
constexpr unsigned launch_length=snap_at+clip(pcmSnap).length;
static_assert(clip(pcmSlide).length<=snap_at);
alignas(4096) static short pcm[3][chunk*2];
alignas(4096) static short launch_pcm[((launch_length+1023)/1024)*2048];
static AudioOutBuffer buffers[4]{};
static bool busy[4]{},opened=false,output_ok=false;
bool available(){return output_ok;}
static std::vector<short> custom;
bool load_startup(const std::string& path){
    std::ifstream file(path,std::ios::binary);
    unsigned char header[12];
    if(!file.read(reinterpret_cast<char*>(header),12)||std::memcmp(header,"RIFF",4)||std::memcmp(header+8,"WAVE",4))return false;
    auto le=[](const unsigned char* b){return unsigned(b[0])|(unsigned(b[1])<<8)|(unsigned(b[2])<<16)|(unsigned(b[3])<<24);};
    bool format=false;
    for(int chunk_id=0;chunk_id<64;++chunk_id){
        if(!file.read(reinterpret_cast<char*>(header),8))return false;
        unsigned size=le(header+4);
        if(size>480000)return false;
        if(!std::memcmp(header,"fmt ",4)){
            unsigned char fmt[16];
            if(size<16||!file.read(reinterpret_cast<char*>(fmt),16))return false;
            format=le(fmt)==0x00010001u&&le(fmt+4)==48000&&le(fmt+12)==0x00100002u;
            size-=16;
        }else if(!std::memcmp(header,"data",4)){
            if(!format||!size||size%2)return false;
            custom.resize(size/2);
            if(!file.read(reinterpret_cast<char*>(custom.data()),size)){custom.clear();return false;}
            return true;
        }
        file.seekg(size+(size&1u),std::ios::cur);
    }
    return false;
}
static Clip current{};
static unsigned cursor=0;
static int gain=0;
void close(){
    if(opened){audoutStopAudioOut();audoutExit();}
    opened=false;current={};cursor=0;
    for(auto& b:busy)b=false;
}
bool open(){
    if(opened)return true;
    output_ok=false;
    if(R_FAILED(audoutInitialize()))return false;
    if(R_FAILED(audoutStartAudioOut())){audoutExit();return false;}
    output_ok=opened=true;
    return true;
}
void queue(int index,short* data,unsigned capacity,unsigned frames){
    auto& b=buffers[index];
    b={};b.buffer=data;b.buffer_size=capacity;b.data_size=frames*4;
    if(R_FAILED(audoutAppendAudioOutBuffer(&b))){output_ok=false;close();return;}
    busy[index]=true;
}
void pump(){
    if(!opened)return;
    if(busy[0]||busy[1]||busy[2]||busy[3]){
        for(int i=0;i<4;++i){
            AudioOutBuffer* released=nullptr;
            u32 count=0;
            if(R_FAILED(audoutGetReleasedAudioOutBuffer(&released,&count))){output_ok=false;close();return;}
            if(!count||!released)break;
            for(int j=0;j<4;++j)if(released==&buffers[j])busy[j]=false;
        }
    }
    if(busy[3])return;
    for(int j=0;j<3&&opened&&cursor<current.length;++j){
        if(busy[j])continue;
        unsigned n=std::min(chunk,current.length-cursor);
        for(unsigned i=0;i<n;++i){
            auto sample=short(current.samples[cursor++]*gain/100);
            pcm[j][2*i]=pcm[j][2*i+1]=sample;
        }
        queue(j,pcm[j],sizeof(pcm[j]),n);
    }
}
void play(Cue cue,int volume){
    if(cue==Cue::Stop){close();return;}
    if(volume<=0||!open())return;
    gain=std::min(volume,100);
    if(cue==Cue::Launch){
        if(busy[3]){close();if(!open())return;}
        current={};cursor=0;
        // A single buffer keeps the two launch sounds in sync across SD stalls.
        for(unsigned i=0;i<launch_length;++i){
            int v=i<clip(pcmSlide).length?pcmSlide[i]:i>=snap_at?pcmSnap[i-snap_at]:0;
            launch_pcm[2*i]=launch_pcm[2*i+1]=short(v*gain/100);
        }
        queue(3,launch_pcm,sizeof(launch_pcm),launch_length);
    }else{
        if(cue==Cue::Custom)current={custom.data(),unsigned(custom.size())};
        else if(cue==Cue::Slide)current=clip(pcmSlide);
        else if(cue==Cue::Snap)current=clip(pcmSnap);
        else current=clips[static_cast<unsigned>(cue)];
        cursor=0;
        pump();
    }
}
#else
bool load_startup(const std::string&){return false;}
bool available(){return false;}
bool open(){return false;}
void pump(){}
void close(){}
void play(Cue,int){}
#endif
}
