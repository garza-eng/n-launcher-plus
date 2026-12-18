// SPDX-License-Identifier: GPL-2.0-or-later
// N Launcher frontend. Uses the nx2-flow/Toronja software canvas; upstream notices are preserved.
#include "gui.hpp"
#include "images.h"
#include "nx2link/sw1_container.hpp"
#include "nx2link/version.hpp"
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <stdexcept>

namespace nlauncher {
using namespace SwitchFrontend::Ui;
namespace {
u32 bg=MakeColor(10,15,32),panel=MakeColor(29,37,57),line=MakeColor(43,54,70);
u32 white=MakeColor(238,244,250),muted=MakeColor(144,162,184),accent=MakeColor(80,226,184);
u32 highlight=MakeColor(36,72,69);
u32 blend_ui(u32 a,u32 b,unsigned weight){
    constexpr u32 mask=0xff00ffu;
    const auto pair=[weight](u32 x,u32 y){return (((x&mask)*(256-weight)+(y&mask)*weight)>>8)&mask;};
    return 0xff000000u|pair(a,b)|(pair(a>>8,b>>8)<<8);
}
void palette(bool light,int tint){
    const u32 dark_inks[]={MakeColor(80,226,184),MakeColor(108,190,255),MakeColor(201,161,255),MakeColor(255,144,151),MakeColor(255,206,98),MakeColor(99,227,244)};
    const u32 light_inks[]={MakeColor(0,109,85),MakeColor(0,89,169),MakeColor(109,55,168),MakeColor(171,40,67),MakeColor(138,79,0),MakeColor(0,102,126)};
    accent=light?light_inks[tint]:dark_inks[tint];
    bg=light?MakeColor(238,243,249):MakeColor(10,15,32);
    panel=light?MakeColor(255,255,255):MakeColor(29,37,57);
    line=light?MakeColor(205,216,229):MakeColor(43,54,70);
    white=light?MakeColor(19,32,51):MakeColor(238,244,250);
    muted=light?MakeColor(67,85,106):MakeColor(159,177,198);
    highlight=blend_ui(bg,accent,36);
}
// ScanGames caches NUP counts as "1 update, 2 added contents".
// Merged files can carry a display version without a separate update record.
struct EmbeddedCounts { unsigned updates{},addons{}; };
EmbeddedCounts embedded_counts(const Flow::Game& g){
    EmbeddedCounts counts;
    if(g.format!="nup" || !g.error.empty() || g.note.empty())return counts;
    std::istringstream input(g.note);
    std::string item;
    while(std::getline(input,item,',')){
        const auto start=item.find_first_not_of(' ');
        if(start==std::string::npos || item[start]<'1'||item[start]>'9')continue;
        const auto space=item.find(' ',start);
        if(space==std::string::npos || space-start>9 || item.find_first_not_of("0123456789",start)!=space)continue;
        const unsigned n=static_cast<unsigned>(std::strtoul(item.c_str()+start,nullptr,10));
        const auto label=item.substr(space+1);
        if(label=="update"||label=="updates")counts.updates=n;
        if(label=="added content"||label=="added contents")counts.addons=n;
    }
    return counts;
}
bool has_nup_update_version(const Flow::Game& g){
    if(g.format!="nup"||!g.error.empty())return false;
    // A base display version alone cannot establish that a patch is present.
    const auto& s=g.update_version;
    const auto begin=s.find_first_not_of(" vV");
    return begin!=std::string::npos && s.find_first_not_of("0123456789. ",begin)==std::string::npos
        && s.find_first_of("123456789",begin)!=std::string::npos;
}
std::string file_version(const Flow::Game& g,const char* missing){
    return g.version.empty()?std::string(missing):g.version;
}

// Rasterize once at 208 x 208 samples, then reuse the 26 x 26 tiles.
struct StatusTiles {
    static constexpr int side=26;
    unsigned char pixels[2][side][side]{};
    static bool inside(bool puzzle,double x,double y){
        const double r=x*x+y*y;
        if(r>=10.75*10.75 && r<=12.65*12.65)return true;
        if(puzzle){
            const auto disk=[](double a,double b){return a*a+b*b<=2.12*2.12;};
            const bool square=x>=-6 && x<=5 && y>=-5 && y<=6;
            const bool tab=disk(x+.5,y+6)||disk(x-6,y-.5);
            const bool hole=disk(x+5.5,y-.5)||disk(x+.5,y-5.5);
            return (square||tab)&&!hole;
        }
        const double ax=x<0?-x:x;
        return (ax<2.5 && ((y>=-7&&y<-5.5)||(y>=-4.5&&y<-3)||(y>=-2&&y<1)))
            || (y>=1 && ax<=7.5-y);
    }
    StatusTiles(){
        for(int type=0;type<2;++type)for(int j=0;j<side;++j)for(int i=0;i<side;++i){
            int hits=0;
            for(int v=0;v<8;++v)for(int u=0;u<8;++u)
                hits+=inside(type!=0,i-13+(u+.5)/8,j-13+(v+.5)/8);
            pixels[type][j][i]=static_cast<unsigned char>(hits);
        }
    }
};
void status_icon(Canvas& c,int x,int y,bool puzzle,bool active){
    static const StatusTiles tiles;
    const auto& tile=tiles.pixels[puzzle];
    for(int j=0;j<StatusTiles::side;++j)
        for(int i=0;i<StatusTiles::side;++i)
            {auto& dst=c.Data()[(y-13+j)*c.Width()+x-13+i];dst=blend_ui(dst,active?white:blend_ui(bg,white,115),tile[j][i]*4);}
}
#include "plus_intro.inc"
void favorite_star(Canvas& c,int cx,int cy){
    static_assert(sizeof(star_rgba)==28*28*4);
    for(int y=0;y<28;++y)for(int x=0;x<28;++x){
        const auto* pixel=star_rgba+4*(y*28+x);
        if(!pixel[3])continue;
        auto& dst=c.Data()[(cy-14+y)*c.Width()+cx-14+x];
        dst=blend_ui(dst,MakeColor(pixel[0],pixel[1],pixel[2]),(pixel[3]*256u+127)/255);
    }
}
void edit_symbol(Canvas& c,int x,int y,int type,u32 ink){
    auto stroke=[&](int a,int b,int d,int e){
        const int n=std::max(std::abs(d-a),std::abs(e-b));
        for(int i=0;i<=n;++i)c.FillRect(x+a+(d-a)*i/n,y+b+(e-b)*i/n,2,2,ink);
    };
    if(type==0){
        stroke(-10,10,-8,4);stroke(-8,4,5,-9);stroke(5,-9,9,-5);
        stroke(9,-5,-4,8);stroke(-4,8,-10,10);stroke(2,-6,6,-2);
    }else if(type==1||type==4){
        stroke(-11,-9,10,-9);stroke(-11,-9,-11,9);stroke(-11,9,10,9);stroke(10,-9,10,9);
        if(type==1){
            stroke(-10,6,-4,0);stroke(-4,0,0,4);stroke(0,4,5,-1);stroke(5,-1,9,3);
            c.FillRoundRect(x-7,y-6,4,4,2,ink);
        }else{stroke(-6,0,6,0);stroke(2,-4,6,0);stroke(2,4,6,0);}
    }else if(type==2){
        for(int d:{-1,1})for(int i:{-1,1}){
            stroke(0,0,d*10,0);stroke(0,0,0,d*10);
            stroke(d*10,0,d*6,i*4);stroke(0,d*10,i*4,d*6);
        }
    }else{
        favorite_star(c,x,y);
    }
}
// Pre-filter large reductions, then bilinearly sample at pixel centers.
// Store only display-sized pixels. The original image remains untouched.
std::vector<u32> scale_cover(const Image& source,int side){
    if(source.Empty()||source.w<=0||source.h<=0||side<=0)return {};
    int width=source.w,height=source.h;
    std::vector<u32> reduced;
    auto read=[&](int pos)->u32{return reduced.empty()?source.px[pos]:reduced[pos];};
    while(width>=2*side && height>=2*side){
        const int w=width/2,h=height/2;
        std::vector<u32> next(w*h);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const int p=2*y*width+2*x;
            const u32 a=read(p),b=read(p+1),d=read(p+width),e=read(p+width+1);
            u32 result=0;
            for(int shift=0;shift<32;shift+=8){
                const u32 sum=((a>>shift)&255u)+((b>>shift)&255u)+((d>>shift)&255u)+((e>>shift)&255u);
                result|=((sum+2)/4)<<shift;
            }
            next[y*w+x]=result;
        }
        reduced.swap(next);width=w;height=h;
    }
    if(width==side&&height==side&&!reduced.empty())return reduced;
    struct Tap {int lo,hi;unsigned weight;};
    auto axis=[side](int n){
        std::vector<Tap> taps(side);
        for(int i=0;i<side;++i){
            const int position=std::clamp((2*i+1)*n*128/side-128,0,(n-1)*256);
            taps[i]={position/256,std::min(n-1,position/256+1),unsigned(position%256)};
        }
        return taps;
    };
    const auto xs=axis(width),ys=axis(height);
    std::vector<u32> out(side*side);
    for(int y=0;y<side;++y){
        const auto v=ys[y];
        for(int x=0;x<side;++x){
            const auto u=xs[x];
            const auto a=read(v.lo*width+u.lo),b=read(v.lo*width+u.hi);
            const auto d=read(v.hi*width+u.lo),e=read(v.hi*width+u.hi);
            u32 pixel=0;
            for(int shift=0;shift<32;shift+=8){
                const auto top=((a>>shift)&255u)*(256-u.weight)+((b>>shift)&255u)*u.weight;
                const auto bottom=((d>>shift)&255u)*(256-u.weight)+((e>>shift)&255u)*u.weight;
                pixel|=((top*(256-v.weight)+bottom*v.weight+32768u)>>16)<<shift;
            }
            out[y*side+x]=pixel;
        }
    }
    return out;
}
void paint_cover(Canvas& c,const std::vector<u32>& pixels,int x,int y,int side,int radius=0){
    for(int dy=0;dy<side;++dy){
        const int d=std::max(0,radius-1-std::min(dy,side-1-dy));
        int inset=0;
        while(inset<radius && (radius-inset)*(radius-inset)+d*d>radius*radius)++inset;
        std::copy_n(pixels.data()+dy*side+inset,side-2*inset,c.Data()+(y+dy)*c.Width()+x+inset);
    }
}
Flow::Settings game_settings(const Flow::Game& game){
    auto path=game.Folder()+"/game.cfg";auto file=std::filesystem::u8path(Flow::OnCard(path));auto backup=file;backup+=".profile-backup";
    if(!std::filesystem::exists(file)&&std::filesystem::exists(backup))std::filesystem::rename(backup,file);
    return Flow::ReadSettings(path);
}
void save_memory(const Flow::Game& game,const nx2link::MemoryProfile& memory){
    auto path=game.Folder()+"/game.cfg";auto cfg=game_settings(game);cfg["memory"]=memory.game_mb?std::to_string(memory.game_mb):"";cfg["room"]=memory.loader_mb?std::to_string(memory.loader_mb):"";
    auto expected=cfg;for(auto it=expected.begin();it!=expected.end();)if(it->second.empty())it=expected.erase(it);else ++it;
    auto stage=path+".profile-part";
    if(!Flow::WriteSettings(stage,cfg)||Flow::ReadSettings(stage)!=expected)throw std::runtime_error("Não foi possível conferir o perfil gravado");
    auto file=std::filesystem::u8path(Flow::OnCard(path)),temporary=std::filesystem::u8path(Flow::OnCard(stage));auto backup=file;backup+=".profile-backup";
    bool existed=std::filesystem::exists(file);if(existed){std::filesystem::remove(backup);std::filesystem::rename(file,backup);}
    try{std::filesystem::rename(temporary,file);}catch(...){if(existed)std::filesystem::rename(backup,file);throw;}
    std::error_code ec;std::filesystem::remove(backup,ec);
    auto told_path=std::filesystem::u8path(Flow::OnCard(game.Folder()+"/told"));
    if(memory.game_mb){
        std::ofstream tf(told_path,std::ios::binary|std::ios::trunc);
        if(tf)tf<<memory.game_mb<<"\n";
    }else{
        std::filesystem::remove(told_path,ec);
    }
}
std::string parent(std::string p){auto n=p.find_last_of('/');return n==0?"/":p.substr(0,n);}
bool sw1_extracted(const Flow::Game& g){return !g.id.empty()&&Flow::Exists(g.Folder()+"/game/info.txt");}
std::string effective_update(const Flow::Game& g){
    if(!g.id.empty()){
        auto cfg=game_settings(g);
        if(cfg["update_path"]=="off")return {};
        if(!cfg["update_path"].empty()&&Flow::Exists(cfg["update_path"]))return cfg["update_path"];
    }
    return g.update_path;
}
bool update_is_disabled(const Flow::Game& g){
    return !g.id.empty()&&game_settings(g)["update_path"]=="off";
}
// The game's DLC files chosen in the update picker (game.cfg dlc_paths, card paths joined by '|'), those still on the card.
std::vector<std::string> picked_dlcs(const Flow::Game& g){
    std::vector<std::string> out;
    if(g.id.empty())return out;
    const std::string all=game_settings(g)["dlc_paths"];
    for(size_t at=0;at<all.size();){
        const size_t end=std::min(all.find('|',at),all.size());
        const std::string one=all.substr(at,end-at);
        if(!one.empty()&&Flow::Exists(one)&&std::find(out.begin(),out.end(),one)==out.end())out.push_back(one);
        at=end+1;
    }
    return out;
}
// Every DLC package of the game: those found in the games folder (the library pairs them by id) and those picked by hand.
std::vector<std::string> game_dlcs(const Flow::Game& g){
    auto out=picked_dlcs(g);
    for(const auto& one:g.dlc_paths)if(std::find(out.begin(),out.end(),one)==out.end())out.push_back(one);
    return out;
}
// The game's DLC turned off (game.cfg dlc=0): none extracted, and the game is told it has none. On by default.
bool dlc_is_off(const Flow::Game& g){return !g.id.empty()&&game_settings(g)["dlc"]=="0";}
// What a Switch 1 package on the card is to a game: 1 an update, 2 one of its DLC, 3 another game's DLC, 0 neither or not
// read (no prod.keys, not a Switch 1 package).
int package_role(const std::string& card_path,const std::string& game_id){
    try{
        nx2link::KeySet keys;std::string kp,ke,e;
        if(!nx2link::load_default_prod_keys(Flow::CardRoot(),keys,kp,ke))return 0;
        nx2link::Input in{std::filesystem::u8path(Flow::OnCard(card_path))};
        nx2link::Sw1Metadata m;
        if(!nx2link::read_sw1_metadata(in,keys,m,e))return 0;
        if(m.is_dlc){
            char hex[20];std::snprintf(hex,sizeof hex,"%016llx",static_cast<unsigned long long>(nx2link::aoc_application_of(m.title_id)));
            std::string id=game_id;for(auto& c:id)c=char(std::tolower(static_cast<unsigned char>(c)));
            return id==hex?2:3;
        }
        return m.is_update?1:0;
    }catch(const std::exception&){return 0;}
}
std::string basename_of(const std::string& p){auto n=p.find_last_of('/');return n==std::string::npos?p:p.substr(n+1);}
struct GameLangOption { const char* code; const char* pt; const char* en; };
constexpr GameLangOption kGameLangs[]={
    {"","Sistema (padrão)","System (default)"},
    {"pt-BR","Português (BR)","Portuguese (BR)"},
    {"es-419","Español (LatAm)","Spanish (LatAm)"},
    {"es","Español (ES)","Spanish (ES)"},
    {"en-US","English (US)","English (US)"},
    {"en-GB","English (UK)","English (UK)"},
    {"fr","Français (FR)","French (FR)"},
    {"fr-CA","Français (CA)","French (CA)"},
    {"de","Deutsch","German"},
    {"it","Italiano","Italian"},
    {"nl","Nederlands","Dutch"},
    {"ru","Russian (ru)","Russian (ru)"},
    {"ja","Japanese (ja)","Japanese (ja)"},
    {"ko","Korean (ko)","Korean (ko)"},
    {"zh-Hans","Chinese Simp.","Chinese Simp."},
    {"zh-Hant","Chinese Trad.","Chinese Trad."}
};
constexpr int kGameLangCount=int(sizeof(kGameLangs)/sizeof(kGameLangs[0]));
int find_game_lang(const std::string& code){
    for(int i=0;i<kGameLangCount;++i)if(code==kGameLangs[i].code)return i;
    return 0;
}
bool remove_tree_safe(const std::filesystem::path& p,std::string& err,int depth=0){
    if(depth>32){err="Directory too deep";return false;}
    std::error_code ec;
    if(!std::filesystem::exists(p,ec))return true;
    if(std::filesystem::is_directory(p,ec)){
        std::vector<std::filesystem::path> children;
        {
            std::filesystem::directory_iterator it(p,ec);
            if(ec){err=ec.message();return false;}
            for(;it!=std::filesystem::directory_iterator();it.increment(ec)){
                if(ec){err=ec.message();return false;}
                children.push_back(it->path());
            }
        }
        // Directory handle must be closed before unlinking children on Horizon OS sdmc:.
        for(const auto& ch:children){
            if(!remove_tree_safe(ch,err,depth+1))return false;
        }
    }
    std::filesystem::remove(p,ec);
    if(ec){
        std::error_code ec2;
        if(std::filesystem::exists(p,ec2)){err=ec.message();return false;}
    }
    return true;
}
}
void Menu::text(Canvas& c,int x,int y,std::string_view s,int size,u32 color){font.Draw(c,x,y,s,size,color?color:white);}
std::string Menu::fit(std::string s,int width,int size){
    if(font.Measure(s,size)<=width)return s;
    while(!s.empty()&&font.Measure(s+"…",size)>width){auto pos=s.size()-1;while(pos>0&&(static_cast<unsigned char>(s[pos])&0xc0)==0x80)--pos;s.resize(pos);}
    return s+"…";
}
namespace {
constexpr const char* covers_dir="/switch/n-launcher/covers";
constexpr const char* custom_file="/switch/n-launcher/appearance.cfg";
std::string appearance_id(const Flow::Game& g){
    if(!g.id.empty())return g.id;
    // Unknown titles retain their overrides until their path changes.
    std::uint64_t hash=14695981039346656037ULL;
    for(unsigned char ch:g.path){hash^=ch;hash*=1099511628211ULL;}
    return "path"+std::to_string(hash);
}
bool cover_name(const std::string& name){
    if(name.empty()||name.find_first_of("/\\:\r\n")!=std::string::npos)return false;
    const auto pos=name.find_last_of('.');
    if(pos==std::string::npos)return false;
    auto ext=name.substr(pos);
    for(char& ch:ext)ch=static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return ext==".jpg"||ext==".jpeg"||ext==".png";
}
bool read_cover(const std::string& name,Image& out){
    out=Image{};
    if(!cover_name(name))return false;
    try{
        Images::LoadFile(Flow::OnCard(std::string(covers_dir)+"/"+name),out,1024);
        if(!out.Empty()&&out.w==out.h)return true;
    }catch(const std::exception&){}
    out=Image{};
    return false;
}
std::size_t prev_char(const std::string& value,std::size_t pos){
    if(!pos)return 0;
    --pos;
    while(pos && (static_cast<unsigned char>(value[pos])&0xc0)==0x80)--pos;
    return pos;
}
std::size_t next_char(const std::string& value,std::size_t pos){
    if(pos>=value.size())return value.size();
    ++pos;
    while(pos<value.size() && (static_cast<unsigned char>(value[pos])&0xc0)==0x80)++pos;
    return pos;
}
std::string keyboard_chars(bool lower){
    return std::string("1234567890")+(lower?"qwertyuiopasdfghjkl'zxcvbnm,.!":"QWERTYUIOPASDFGHJKL'ZXCVBNM,.!")+"-:()&+?/#_";
}
}
std::string Menu::display_title(const Flow::Game& g)const{
    auto it=appearance.find("name_"+appearance_id(g));
    return it==appearance.end()||it->second.empty()?g.title:it->second;
}
void Menu::save_appearance(bool cover,const std::string& value){
    const auto& g=games[selected];
    const std::string key=std::string(cover?"cover_":"name_")+appearance_id(g);
    auto changed=appearance;
    if(value.empty())changed.erase(key);else changed[key]=value;
    if(!persist(std::move(changed)))return;
    if(cover)icons.erase(g.id.empty()?g.path:g.id);
    else if(sort_mode==1||!query.empty()){
        const auto id=appearance_id(g);
        rebuild_view(id);
        if(games.empty()||appearance_id(games[selected])!=id){screen=Screen::Library;return;}
    }
    preview.clear();
    screen=from_edit?Screen::Edit:Screen::Options;
}
bool Menu::persist(Flow::Settings changed,bool quiet){
    try{
        changed["schema"]="1";
        namespace fs=std::filesystem;
        const auto file=fs::u8path(Flow::OnCard(custom_file));
        fs::create_directories(file.parent_path());
        const auto tmp=std::string(custom_file)+".tmp";
        const auto stage=fs::u8path(Flow::OnCard(tmp));
        const auto backup=fs::u8path(Flow::OnCard(std::string(custom_file)+".bak"));
        if(!Flow::WriteSettings(tmp,changed)||Flow::ReadSettings(tmp)!=changed)
            throw std::runtime_error(tr("Verifique o cartão SD.","Check SD card space and file names."));
        if(fs::exists(file)){
            if(fs::exists(backup))fs::remove(backup);
            fs::rename(file,backup);
        }
        try{fs::rename(stage,file);}
        catch(...){if(fs::exists(backup))fs::rename(backup,file);throw;}
        appearance.swap(changed);
        return true;
    }catch(const std::exception& e){
        if(!quiet)report(tr("Não foi possível salvar","Could not save"),e.what());
        return false;
    }
}
// Library-only classifications never modify the format or launch mode.
bool Menu::first_tab(const Flow::Game& g)const{
    const auto it=appearance.find("tab_"+appearance_id(g));
    return it==appearance.end()?g.is_switch1:it->second=="1";
}
namespace {
constexpr Menu::Cue sound_list[]={Menu::Cue::Stop,Menu::Cue::Move,Menu::Cue::Select,Menu::Cue::Back,Menu::Cue::Favorite,Menu::Cue::Error,Menu::Cue::Slide,Menu::Cue::Snap,Menu::Cue::Tab,Menu::Cue::Custom};
constexpr const char* sound_names[]={"Off","Move","Select","Back","Favorite","Error","Slide","Snap","Tab","startup.wav"};
}
#include "library_plus.inc"
namespace {
constexpr const char* wall_dir="/switch/n-launcher/backgrounds";
std::string duration_text(unsigned long seconds){
    return std::to_string(seconds/3600)+" h "+std::to_string(seconds/60%60)+" min";
}
}
namespace {
std::string last_date(unsigned long stamp,bool english){
    if(!stamp)return english?"Last played  —":"Última vez  —";
    std::time_t t=std::time_t(stamp);
    char date[24]{};
    const auto* local=std::localtime(&t);
    if(!local||!std::strftime(date,sizeof date,english?"%m/%d/%Y":"%d/%m/%Y",local))return "—";
    return std::string(english?"Last played  ":"Última vez  ")+date;
}
// Separable sliding box filter. One scanline of scratch, only on wallpaper load.
void soften(std::vector<u32>& pixels){
    u32 scratch[1280];
    auto pass=[&](int count,int length,int stride,int pitch){
        for(int i=0;i<count;++i){
            u32* row=pixels.data()+i*pitch;
            int r=0,g=0,b=0;
            auto add=[&](int x,int sign){
                auto v=row[std::clamp(x,0,length-1)*stride];
                r+=int(v&255)*sign;g+=int((v>>8)&255)*sign;b+=int((v>>16)&255)*sign;
            };
            for(int x=-7;x<=7;++x)add(x,1);
            for(int x=0;x<length;++x){
                scratch[x]=MakeColor(r/15,g/15,b/15);
                add(x-7,-1);add(x+8,1);
            }
            for(int x=0;x<length;++x)row[x*stride]=scratch[x];
        }
    };
    pass(720,1280,1,1280);pass(1280,720,1280,1);
}
}
void Menu::startup_chime(){
    if(startup&&volume&&menu_audio&&play)play(sound_list[startup],volume);
}
void Menu::use_palette(){
    palette(light,tint==6?0:tint);
    if(tint!=6)return;
    accent=MakeColor(rgb[0],rgb[1],rgb[2]);
    // Preserve the stored RGB choice and adjust contrast for the current theme.
    const int luma=(rgb[0]*30+rgb[1]*59+rgb[2]*11)/100;
    if(light&&luma>115)accent=blend_ui(accent,MakeColor(0,0,0),256-115*256/luma);
    if(!light&&luma<155)accent=blend_ui(accent,MakeColor(255,255,255),(155-luma)*256/(255-luma));
    highlight=blend_ui(bg,accent,36);
}
void Menu::refresh_recent(){
    recent.clear();
    if(!recent_row)return;
    for(int i=0;i<int(games.size());++i){
        auto seq=number(appearance,"played_"+appearance_id(games[i]));
        if(!seq)continue;
        auto pos=recent.begin();
        while(pos!=recent.end()&&number(appearance,"played_"+appearance_id(games[*pos]))>=seq)++pos;
        recent.insert(pos,i);
        if(recent.size()>3)recent.pop_back();
    }
}
void Menu::choose_random(){
    screen=Screen::Library;
    if(hidden_only||games.empty())return;
    if(!random_state)random_state=unsigned(std::chrono::steady_clock::now().time_since_epoch().count())|1u;
    unsigned count=0;
    int pick=-1;
    for(int i=0;i<int(games.size());++i){
        if(!games[i].error.empty()||i==selected)continue;
        random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;
        if(random_state%++count==0)pick=i;
    }
    if(pick>=0)selected=pick;
    last_focus=-1;
}
void Menu::draw_stats(Canvas& c){
    unsigned long sum=0,runs=0,best=0,last=0;
    std::string top="—",latest="—";
    for(const auto& g:games){
        auto id=appearance_id(g);
        auto seconds=number(appearance,"seconds_"+id);
        auto stamp=number(appearance,"last_"+id);
        sum+=seconds;runs+=number(appearance,"runs_"+id);
        if(seconds>best){best=seconds;top=display_title(g);}
        if(stamp>last){last=stamp;latest=display_title(g);}
    }
    text(c,274,180,tr("Estatísticas","Statistics"),27);
    text(c,775,178,tr("Seleção atual","Current view"),17,muted);
    text(c,274,240,tr("Tempo estimado","Estimated play time"),18,muted);
    text(c,274,284,duration_text(sum),30,accent);
    text(c,703,240,tr("Aberturas","Launches"),18,muted);
    text(c,703,284,std::to_string(runs),30,accent);
    c.FillRect(274,310,730,1,line);
    text(c,274,356,tr("Mais jogado","Most played"),18,muted);
    text(c,274,397,fit(top,505,23),23);
    text(c,790,397,duration_text(best),17,accent);
    text(c,274,453,last_date(last,english),18,muted);
    text(c,274,494,fit(latest,710,23),23);
    text(c,274,563,tr("B  Voltar","B  Back"),18,accent);
}
void Menu::draw_title(Canvas& c,int x,int y,int width,const std::string& name,long long ms){
    const int overflow=int(font.Measure(name,18))-width;
    if(overflow<=0){text(c,x,y,name,18,white);return;}
    const int travel=overflow*24;
    const int phase=int(ms%(2*travel+2000));
    int offset=std::clamp(std::min(phase-850,2*travel+1850-phase),0,travel)/24;
    // Render a short UTF-8 window, restoring the pixels outside the title bounds.
    std::size_t start=0,end=0;
    int prev=0;
    while(end<name.size()){
        do{++end;}while(end<name.size()&&(static_cast<unsigned char>(name[end])&192)==128);
        const int measured=int(font.Measure(name.substr(0,end),18));
        if(measured<=offset){start=end;prev=measured;}
        if(measured>offset+width+2)break;
    }
    const int left=std::max(0,x-32),right=std::min(int(c.Width()),x+width+32);
    u32 saved[32][64];
    for(int i=0;i<32;++i){
        auto row=c.Data()+(y-23+i)*c.Width();
        std::copy(row+left,row+x,saved[i]);
        std::copy(row+x+width,row+right,saved[i]+32);
    }
    text(c,x+prev-offset,y,name.substr(start,end-start),18,white);
    for(int i=0;i<32;++i){
        auto row=c.Data()+(y-23+i)*c.Width();
        std::copy_n(saved[i],x-left,row+left);
        std::copy_n(saved[i]+32,right-x-width,row+x+width);
    }
}

void Menu::close_session(){
    if(!appearance.count("active_game"))return;
    auto cfg=appearance;
    const auto now=std::time(nullptr);
    const auto start=number(cfg,"active_time");
    if(start&&now>0&&static_cast<unsigned long>(now)>start){
        const auto delta=static_cast<unsigned long>(now)-start;
        const auto key="seconds_"+cfg.at("active_game");
        if(delta<=43200)cfg[key]=std::to_string(number(cfg,key)+delta);
    }
    cfg.erase("active_game");cfg.erase("active_time");
    persist(std::move(cfg),true);
}
void Menu::load_wall(){
    wall.clear();
    const auto it=appearance.find("wall");
    if(it==appearance.end()||!cover_name(it->second))return;
    try{
        Image src{};
        Images::LoadFile(Flow::OnCard(std::string(wall_dir)+"/"+it->second),src,1920);
        if(src.Empty()||src.w<=0||src.h<=0)return;
        std::vector<u32> result(1280*720);
        const double step=std::min(src.w/1280.,src.h/720.);
        for(int y=0;y<720;++y){
            int sy=std::clamp(int(src.h*.5+(y-359.5)*step),0,int(src.h)-1);
            for(int x=0;x<1280;++x){
                int sx=std::clamp(int(src.w*.5+(x-639.5)*step),0,int(src.w)-1);
                result[y*1280+x]=blend_ui(bg,src.px[sy*src.w+sx],light?46:49);
            }
        }
        if(blur)soften(result);
        wall.swap(result);
    }catch(const std::exception&){}
}
void Menu::visual_input(Keys k){
    if(k.b){screen=Screen::Settings;return;}
    if(k.up)visual_row=(visual_row+6)%7;
    if(k.down)visual_row=(visual_row+1)%7;
    if(!k.a&&!k.left&&!k.right)return;
    auto cfg=appearance;
    if(visual_row==0)cfg["light"]=light?"0":"1";
    else if(visual_row==1&&k.a){rgb_row=0;screen=Screen::RGB;return;}
    else if(visual_row==1)cfg["tint"]=std::to_string((tint+(k.left?6:1))%7);
    else if(visual_row==3)cfg["blur"]=blur?"0":"1";
    else if(visual_row==4)cfg["reflection"]=reflection?"0":"1";
    else if(visual_row==5)cfg["recents"]=recent_row?"0":"1";
    else if(visual_row==6)cfg["speed"]=std::to_string((speed+(k.left?3:1))%4);
    else try{
        std::filesystem::create_directories(std::filesystem::u8path(Flow::OnCard(wall_dir)));
        std::vector<std::string> files,choices{""};
        Flow::ListFolders(wall_dir,&files);
        for(auto& f:files)if(cover_name(f))choices.push_back(f);
        std::sort(choices.begin()+1,choices.end());
        auto pos=std::find(choices.begin(),choices.end(),cfg["wall"]);
        const int n=int(choices.size());
        const int i=pos==choices.end()?0:(int(pos-choices.begin())+(k.left?n-1:1))%n;
        if(i)cfg["wall"]=choices[i];else cfg.erase("wall");
    }catch(const std::exception& ex){report(tr("Imagem","Background"),ex.what());return;}
    if(!persist(std::move(cfg)))return;
    light=number(appearance,"light")==1;
    tint=int(number(appearance,"tint")%7);
    use_palette();
    read_preferences();refresh_recent();
    if(visual_row==0||visual_row==2||visual_row==3)load_wall();
}
void Menu::draw(Canvas& c){
    using Clock=std::chrono::steady_clock;
    use_palette();
    if(speed==3){transition=false;previous.clear();}
    if(transition){
        transition=false;
        try{previous.assign(c.Data(),c.Data()+1280*720);}
        catch(const std::bad_alloc&){previous.clear();}
        motion_start=Clock::now();
    }
    draw_page(c);
    has_frame=!working&&!launch_active;
    if(previous.empty())return;
    const float t=std::chrono::duration<float>(Clock::now()-motion_start).count()/((slide?.16f:.12f)*(speed==0?1.6f:speed==2?.65f:1.f));
    if(t>=1||!has_frame){previous.clear();return;}
    const float ease=t*t*(3-2*t);
    const int shift=slide?int((switch1_tab?-32:32)*(1-ease)):0;
    const int offset=slide?0:int(9*(1-ease));
    const unsigned weight=unsigned(256*ease);
    for(int y=719;y>=0;--y){
        auto* row=c.Data()+y*1280;
        const auto* from=c.Data()+std::max(0,y-offset)*1280;
        for(int j=0;j<1280;++j){
            const int x=shift>0?1279-j:j;
            const int src=x-shift;
            row[x]=blend_ui(previous[y*1280+x],src>=0&&src<1280&&y>=offset?from[src]:bg,weight);
        }
    }
}

void Menu::sort_shelf(std::vector<Flow::Game>& shelf)const{
    auto rank=[this](const Flow::Game& g){
        const auto it=appearance.find("rank_"+appearance_id(g));
        return it==appearance.end()?~0ul:std::strtoul(it->second.c_str(),nullptr,10);
    };
    std::stable_sort(shelf.begin(),shelf.end(),[&](const auto& a,const auto& b){
        if(sort_mode==1)return folded(display_title(a))<folded(display_title(b));
        if(sort_mode>=2){
            const std::string key=sort_mode==2?"played_":"added_";
            auto x=number(appearance,key+appearance_id(a)),y=number(appearance,key+appearance_id(b));
            if(x!=y)return x>y;
        }
        return rank(a)<rank(b);});
}
void Menu::relocate(int to){
    if(to<0||to>=int(games.size())||to==selected)return;
    auto b=games.begin();
    if(to<selected)std::rotate(b+to,b+selected,b+selected+1);
    else std::rotate(b+selected,b+selected+1,b+to+1);
    selected=to;refresh_recent();
}
void Menu::show_cover(){
    Image original{};
    if(cover_index>0)read_cover(cover_files[cover_index-1],original);
    else{
        const auto& g=games[selected];
        if(!g.id.empty())Images::LoadFile(Flow::OnCard(std::string(Flow::kCache)+"/"+g.id+".jpg"),original,256);
    }
    preview=scale_cover(original,256);
}
void Menu::open_covers(){
    cover_files.clear();cover_index=0;
    try{
        std::filesystem::create_directories(std::filesystem::u8path(Flow::OnCard(covers_dir)));
        std::vector<std::string> files;
        Flow::ListFolders(covers_dir,&files);
        for(const auto& f:files)if(cover_name(f))cover_files.push_back(f);
        std::sort(cover_files.begin(),cover_files.end());
        const auto it=appearance.find("cover_"+appearance_id(games[selected]));
        if(it!=appearance.end()){
            auto pos=std::find(cover_files.begin(),cover_files.end(),it->second);
            if(pos!=cover_files.end())cover_index=int(pos-cover_files.begin())+1;
        }
        show_cover();screen=Screen::Cover;
    }catch(const std::exception& e){report(tr("Erro na pasta","Cover folder error"),e.what());}
}
void Menu::save(){auto cfg=Flow::ReadSettings(Flow::kMenuCfg);cfg["games"]=folder;Flow::WriteSettings(Flow::kMenuCfg,cfg);}
void Menu::scan(){
    if(read_storage)storage=read_storage();
    last_focus=-1;
    appearance=Flow::ReadSettings(custom_file);
    if(appearance.empty()&&!Flow::Exists(custom_file))
        appearance=Flow::ReadSettings(std::string(custom_file)+".bak");
    if(initial_scan)close_session();
    read_preferences();
    light=number(appearance,"light")==1;
    tint=int(number(appearance,"tint")%7);
    use_palette();
    load_wall();
    games=Flow::ScanGames(folder);
    for(auto& g:games){
        if(!g.is_switch1&&g.format=="nup"&&!g.id.empty()&&Flow::ReadSettings(g.Folder()+"/game.cfg")["force_lfs"]=="1")
            g.is_switch1=true;
    }
    if(initial_scan){
        switch1_tab=!games.empty() && std::all_of(games.begin(),games.end(),
            [this](const Flow::Game& g){return first_tab(g);});
        initial_scan=false;
    }
    tabs_dirty=false;
    badge_flags.clear();
    catalog=std::move(games);
    auto cfg=appearance;
    const auto serial=std::to_string(number(cfg,"sequence")+1);
    bool fresh=false;
    for(const auto& g:catalog){
        auto key="added_"+appearance_id(g);
        if(!cfg.count(key)){cfg[key]=serial;fresh=true;}
    }
    if(fresh){cfg["sequence"]=serial;persist(std::move(cfg),true);}
    read_preferences();
    rebuild_view();
    icons.clear();
}
std::string Menu::game_language_code()const{
    return (game_lang>=0&&game_lang<kGameLangCount)?std::string(kGameLangs[game_lang].code):std::string{};
}
namespace {void warm_launch_art();}
void Menu::start(){if(animate_before_launch)warm_launch_art();auto cfg=Flow::ReadSettings(Flow::kMenuCfg);automatic_updates=cfg["plus_check_updates"]=="1";startup_check_pending=automatic_updates;english=cfg["language"]=="en";beta_updates=cfg["update_channel"]=="beta";allow_exploit_donors=cfg["allow_exploit_donors"]=="1";game_lang=find_game_lang(cfg["game_language"]);if(cfg.count("games")&&Flow::IsFolder(cfg["games"]))folder=cfg["games"];scan();}
void Menu::folders(){dirs=Flow::ListFolders(picker);dirs.erase(std::remove_if(dirs.begin(),dirs.end(),[](const std::string& s){auto tail=s.size()>=4?s.substr(s.size()-4):"";std::transform(tail.begin(),tail.end(),tail.begin(),[](unsigned char c){return std::tolower(c);});return tail==".nup"||tail==".nsp"||tail==".nsz"||tail==".xci";}),dirs.end());folder_cursor=0;}
std::vector<std::string> Menu::message_lines(){
    std::vector<std::string> lines;std::istringstream input(detail);std::string paragraph;
    while(std::getline(input,paragraph)){auto wrapped=WrapLines(font,paragraph,19,720);if(wrapped.empty())lines.emplace_back();else lines.insert(lines.end(),wrapped.begin(),wrapped.end());}
    return lines;
}
void Menu::report(std::string t,std::string d,bool b,float f){title=std::move(t);detail=std::move(d);if(!working||!b)cancel=false;working=b;if(!b)launch_active=false;progress=f;message_scroll=0;screen=Screen::Message;}
void Menu::finish_job(std::string t,std::string d){report(std::move(t),std::move(d));}
Request Menu::request(Action action){
    if(action==Action::None)return {};
    const auto upd=games[selected].format!="nup"?effective_update(games[selected]):std::string{};
    const auto dlcs=games[selected].format!="nup"?game_dlcs(games[selected]):std::vector<std::string>{};
    const bool dlc_off=games[selected].format!="nup"&&dlc_is_off(games[selected]);
    if(action==Action::LaunchSw1||action==Action::ListDonors){return {action,games[selected].path,games[selected].id,games[selected].title,{},upd,dlcs,dlc_off};}
    try{auto cfg=game_settings(games[selected]);return {action,games[selected].path,games[selected].id,games[selected].title,{nx2link::parse_memory(cfg["memory"],true),nx2link::parse_memory(cfg["room"],false)},upd,dlcs,dlc_off};}
    catch(const std::exception& e){report(tr("Perfil de memória inválido","Invalid memory profile"),std::string(e.what())+tr(". Abra Memória por jogo para restaurar o automático.",". Open Per-game memory to restore Automatic."));return {};}
}
void Menu::load_update_entries(){
    upd_entries.clear();
    upd_entries.push_back(std::string("[OFF] ")+tr("Desativar update (usar apenas jogo base)","Disable update (base game only)"));
    std::vector<std::string> files;
    auto subs=Flow::ListFolders(upd_picker,&files);
    for(const auto& d:subs){
        const auto ck=nx2link::detect_container_kind(d);
        if(ck==nx2link::ContainerKind::Nsp||ck==nx2link::ContainerKind::Nsz)upd_entries.push_back("[UPD] "+d);
        else if(ck==nx2link::ContainerKind::Unknown)upd_entries.push_back("[DIR] "+d);
    }
    for(const auto& f:files){
        const auto ck=nx2link::detect_container_kind(f);
        if(ck==nx2link::ContainerKind::Nsp||ck==nx2link::ContainerKind::Nsz)upd_entries.push_back("[UPD] "+f);
    }
    upd_cursor=0;
}
void Menu::open_update_picker(){
    upd_picker=Flow::IsFolder(folder)?folder:"/";
    load_update_entries();
    screen=Screen::UpdatePicker;
}
void Menu::open_memory(){
    if(games[selected].id.empty()){report(tr("Título não identificado","Unidentified title"),tr("Verifique o NUP antes de configurar o perfil.","Inspect the NUP before configuring its profile."));return;}
    try{auto cfg=game_settings(games[selected]);
        try{memory={nx2link::parse_memory(cfg["memory"],true),nx2link::parse_memory(cfg["room"],false)};}catch(...){memory={};}
        memory_cursor=0;screen=Screen::Memory;
    }catch(const std::exception& e){report(tr("Não foi possível abrir o perfil","Could not open profile"),e.what());}
}
void Menu::offer_update(const std::string& version,uint64_t size){working=false;update_version=version;update_size=size;screen=Screen::Update;}
void Menu::offer_restart(){working=false;screen=Screen::Restart;}
void Menu::load_game_mods(const Flow::Game& g){
    mod_entries.clear();
    if(g.id.empty())return;
    std::error_code ec;
    const auto mp=std::filesystem::u8path(Flow::OnCard(g.Folder()+"/mods"));
    if(!std::filesystem::is_directory(mp,ec)||ec)return;
    auto dir_has_file=[](const std::filesystem::path& p){
        std::error_code fec;
        if(!std::filesystem::is_directory(p,fec)||fec)return false;
        for(auto it=std::filesystem::recursive_directory_iterator(p,std::filesystem::directory_options::skip_permission_denied,fec);
            !fec&&it!=std::filesystem::recursive_directory_iterator();it.increment(fec)){
            if(it->is_regular_file(fec)&&!fec)return true;
        }
        return false;
    };
    std::vector<std::string> names;
    bool has_root=false;
    for(auto it=std::filesystem::directory_iterator(mp,ec);!ec&&it!=std::filesystem::directory_iterator();it.increment(ec)){
        std::error_code tec;
        const std::string nm=it->path().filename().u8string();
        if(nm.empty()||nm[0]=='.')continue;
        if(it->is_directory(tec)&&!tec){
            if(nm=="romfs"||nm=="exefs"){
                if(dir_has_file(it->path()))has_root=true;
            }else if(dir_has_file(it->path())){
                names.push_back(nm);
            }
        }else if(it->is_regular_file(tec)&&!tec){
            has_root=true;
        }
    }
    std::sort(names.begin(),names.end());
    if(has_root)names.push_back(".");
    if(names.empty())return;
    auto gcfg=game_settings(g);
    const auto it_en=gcfg.find("mods_enabled");
    if(it_en!=gcfg.end()){
        const std::string& v=it_en->second;
        for(const auto& nm:names){
            bool on=false;
            if(v!="NONE"){
                std::size_t pos=0;
                while(pos<=v.size()){
                    const std::size_t bar=v.find('|',pos);
                    const std::string tok=v.substr(pos,bar==std::string::npos?std::string::npos:bar-pos);
                    if(tok==nm){on=true;break;}
                    if(bar==std::string::npos)break;
                    pos=bar+1;
                }
            }
            mod_entries.push_back({nm,on});
        }
    }else{
        const bool def_on=(gcfg["mods"]!="0");
        for(const auto& nm:names)mod_entries.push_back({nm,def_on});
    }
}
void Menu::save_game_mods(const Flow::Game& g){
    if(g.id.empty())return;
    std::string val;
    for(const auto& m:mod_entries){
        if(!m.enabled)continue;
        if(!val.empty())val+='|';
        val+=m.name;
    }
    if(val.empty())val="NONE";
    auto cfg=game_settings(g);
    cfg["mods_enabled"]=val;
    cfg.erase("mods");
    Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
}
void Menu::show_mods_help(const Flow::Game& g){
    const std::string base_rel=g.Folder()+"/mods";
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(Flow::OnCard(base_rel)),ec);
    std::string msg=tr("Pasta de mods pronta!\n\nJogo: ","Mods folder ready!\n\nGame: ");
    msg+=g.title+" ("+g.id+")\n";
    msg+=tr("Pasta: SD:","Folder: SD:")+base_rel+"/\n\n";
    msg+=english
        ?("How to add mods (works the same for Switch 1 & Switch 2):\n"
          "1. Copy each mod's own folder (with romfs/ and/or exefs/*.ips) directly into:\n"
          "   SD:"+base_rel+"/\n"
          "   Example: SD:"+base_rel+"/GerudoJoueuse/romfs/...\n"
          "2. Reopen Y -> Game options -> Mods to see every mod in a checklist.\n"
          "3. Press A to enable or disable each mod individually without deleting files.")
        :("Como adicionar mods (funciona igual no Switch 1 e Switch 2):\n"
          "1. Copie a pasta mãe de cada mod (com romfs/ e/ou exefs/*.ips) diretamente para dentro de:\n"
          "   SD:"+base_rel+"/\n"
          "   Exemplo: SD:"+base_rel+"/GerudoJoueuse/romfs/...\n"
          "2. Volte em Y -> Opções do jogo -> Mods para ver todos os mods em lista.\n"
          "3. Aperte A para ativar ou desativar cada mod individualmente sem apagar os arquivos.");
    report(tr("Mods do jogo","Game mods"),msg);
}
void Menu::open_donors(std::vector<DonorEntry> list){
    working=false;donors=std::move(list);donor_cursor=0;selected_donor=0;donor_reqs.clear();
    if(!games.empty()&&!games[selected].id.empty()){
        auto cfg=game_settings(games[selected]);
        if(cfg["donor_mode"]=="chosen"&&!cfg["donor_id"].empty()){
            selected_donor=std::strtoull(cfg["donor_id"].c_str(),nullptr,16);
            for(size_t i=0;i<donors.size();++i)if(donors[i].id==selected_donor){donor_cursor=int(i)+1;break;}
        }
        nx2link::Sw1ExtractInfo ex;
        if(nx2link::read_extracted_sw1_info(std::filesystem::u8path(Flow::OnCard(games[selected].Folder()+"/game")),ex)){
            donor_reqs=nx2link::format_sw1_donor_reqs(ex,english);
        }else{
            donor_reqs=tr("Extraia o jogo uma vez para ver os requisitos de doador (SysRes / serviços).",
                          "Extract the game once to inspect donor requirements (SysRes / services).");
        }
    }
    screen=Screen::Donor;
}
bool Menu::begin_startup_check(Action requested,bool operation_active){
    if(!automatic_updates||requested==Action::CheckUpdate)startup_check_pending=false;
    if(!startup_check_pending||operation_active||!in_library()||requested!=Action::None)return false;
    startup_check_pending=false;return true;
}
void Menu::finish_auto_check(bool failed,bool canceled){working=false;cancel=false;screen=Screen::Library;update_notice=failed&&!canceled?tr("Não foi possível verificar atualizações. R permite tentar novamente.","Could not check for updates. Press R to try again."):"";}
void Menu::sound(Cue cue){
    if(!play)return;
    if(cue==Cue::Stop){play(cue,0);return;}
    if(volume>0&&(cue==Cue::Launch?launch_audio:menu_audio))play(cue,volume);
}
Request Menu::update(Keys k){
    const auto before=screen;
    const bool tab=switch1_tab,was_busy=working;
    const int old=selected;
    const bool fav=before==Screen::Edit&&edit_row==3&&k.a;
    auto result=handle(k);
    if(before!=screen||tab!=switch1_tab){
        transition=has_frame&&!working&&!was_busy&&!launch_active&&!opening;
        slide=tab!=switch1_tab;
    }
    if(before==Screen::Audio&&audio_row>=3&&k.a)return result;
    if(was_busy){
        if(k.b){sound(Cue::Stop);sound(Cue::Back);}
    }else if(opening)sound(Cue::Launch);
    else if(screen==Screen::Message&&before!=screen&&!working)sound(Cue::Error);
    else if(tab!=switch1_tab)return result;
    else if(fav)sound(Cue::Favorite);
    else if(k.b||(before==Screen::Rename&&k.x))sound(Cue::Back);
    else if(k.a||k.x||k.y||k.plus||k.minus||k.r3||before!=screen)sound(Cue::Select);
    else if(old!=selected||k.up||k.down||k.left||k.right||k.l||k.r||k.l3)sound(Cue::Move);
    return result;
}
Request Menu::handle(Keys k){
    if(screen==Screen::Audio||screen==Screen::View||screen==Screen::Groups||screen==Screen::RemoveGroup){
        view_input(k);return {};
    }
    if(opening){
        if(k.b){
            opening=launch_active=working=cancel=false;
            screen=Screen::Library;
            return {};
        }
        // Keep polling input while the controller halves slide in.
        if(std::chrono::steady_clock::now()-launch_origin<std::chrono::milliseconds(620))return {};
        opening=false;
        return prepare_selected();
    }
    if(working){if(k.b)cancel=true;return {};}
    if(screen==Screen::Stats){if(k.b)screen=Screen::View;return {};}
    if(screen==Screen::RGB){
        if(k.b){read_preferences();screen=Screen::Visual;return {};}
        if(k.up)rgb_row=(rgb_row+2)%3;
        if(k.down)rgb_row=(rgb_row+1)%3;
        rgb[rgb_row]=std::clamp(rgb[rgb_row]+(k.right-k.left)+16*(k.r-k.l),0,255);
        if(k.a){
            auto cfg=appearance;
            for(int i=0;i<3;++i)cfg["rgb"+std::to_string(i)]=std::to_string(rgb[i]);
            cfg["tint"]="6";
            if(persist(std::move(cfg))){tint=6;screen=Screen::Visual;}
            else read_preferences();
        }
        return {};
    }
    if(screen==Screen::Edit){
        if(k.y){
            auto cfg=appearance;
            auto key="hidden_"+appearance_id(games[selected]);
            if(hidden_only)cfg.erase(key);else cfg[key]="1";
            if(persist(std::move(cfg))){screen=Screen::Library;rebuild_view();}
            return {};
        }
        if(k.b){screen=Screen::Library;return {};}
        if(k.x){screen=Screen::Library;scan();return {};}
        if(k.up)edit_row=(edit_row+5)%6;
        if(k.down)edit_row=(edit_row+1)%6;
        if(!k.a)return {};
        const auto& g=games[selected];
        if(edit_row==0){
            draft=display_title(g);caret=draft.size();blink_start=frames;letter=0;lower_case=false;screen=Screen::Rename;
        }else if(edit_row==1)open_covers();
        else if(edit_row==5){assign_group=true;group_row=0;screen=Screen::Groups;}
        else if(edit_row==2){
            if(filtered()||sort_mode){
                report(tr("Ordem manual","Manual order"),tr("Limpe os filtros e use a ordem manual em R3.","Open R3, clear filters and choose Manual sort to move games."));
                return {};
            }
            move_start=selected;screen=Screen::Move;
        }
        else{
            auto changed=appearance;
            const auto id=appearance_id(g);
            if(edit_row==3){
                const auto key="fav_"+id;
                if(changed.count(key))changed.erase(key);else changed[key]="1";
                if(persist(std::move(changed))&&favorites_only){screen=Screen::Library;rebuild_view();}
            }else{
                if(g.is_switch1!=switch1_tab)changed.erase("tab_"+id);
                else changed["tab_"+id]=switch1_tab?"2":"1";
                changed.erase("rank_"+id);
                if(persist(std::move(changed))){
                    screen=Screen::Library;
                    switch1_tab=!switch1_tab;
                    other_selection=selected;
                    scan();
                    for(int i=0;i<int(games.size());++i)
                        if(appearance_id(games[i])==id){selected=i;break;}
                }
            }
        }
        return {};
    }
    if(screen==Screen::Move){
        if(k.b){relocate(move_start);screen=Screen::Edit;return {};}
        if(k.a){
            auto changed=appearance;
            for(int i=0;i<int(games.size());++i)
                changed["rank_"+appearance_id(games[i])]=std::to_string(i);
            if(persist(std::move(changed)))screen=Screen::Edit;
            else relocate(move_start);
            return {};
        }
        if(k.left)relocate(selected-1);
        if(k.right)relocate(selected+1);
        if(k.up)relocate(std::max(0,selected-4));
        if(k.down)relocate(std::min(int(games.size())-1,selected+4));
        return {};
    }
    if(screen==Screen::Rename){
        if(k.x){
            screen=typing==1?Screen::View:typing?Screen::Groups:from_edit?Screen::Edit:Screen::Options;
            typing=0;return {};
        }
        if(k.plus){
            auto first=draft.find_first_not_of(" ");
            finish_typing(first==std::string::npos?std::string{}:draft.substr(first,draft.find_last_not_of(" ")-first+1));
            return {};
        }
        if(k.left)letter=(letter+49)%50;
        if(k.right)letter=(letter+1)%50;
        if(k.up)letter=(letter+40)%50;
        if(k.down)letter=(letter+10)%50;
        if(k.l3)lower_case=!lower_case;
        if(k.l||k.r||k.minus||k.b||k.a||k.y)blink_start=frames;
        if(k.l!=k.r)caret=k.l?prev_char(draft,caret):next_char(draft,caret);
        if(k.minus){draft.clear();caret=0;}
        else if(k.b){
            const auto start=prev_char(draft,caret);
            draft.erase(start,caret-start);
            caret=start;
        }else if((k.a||k.y) && draft.size()<96){
            draft.insert(caret,1,k.y?' ':keyboard_chars(lower_case)[letter]);
            ++caret;
        }
        return {};
    }
    if(screen==Screen::Cover){
        if(k.b){preview.clear();screen=from_edit?Screen::Edit:Screen::Options;return {};}
        if(k.x){open_covers();return {};}
        const int old=cover_index;
        const int last=static_cast<int>(cover_files.size());
        if(k.up)cover_index=cover_index?cover_index-1:last;
        if(k.down)cover_index=cover_index==last?0:cover_index+1;
        if(k.left)cover_index=std::max(0,cover_index-6);
        if(k.right)cover_index=std::min(last,cover_index+6);
        if(cover_index!=old)show_cover();
        if(k.a&&(cover_index==0||!preview.empty()))
            save_appearance(true,cover_index?cover_files[cover_index-1]:std::string{});
        return {};
    }
    if(screen==Screen::Visual){visual_input(k);return {};}
    if(screen==Screen::PlayTime){
        if(k.b){screen=Screen::Options;return {};}
        if(k.x)edit_minutes=0;
        const int delta=(k.right-k.left)+60*(k.up-k.down);
        edit_minutes=std::clamp<long>(long(edit_minutes)+delta,0,6000000);
        if(k.a){
            auto cfg=appearance;
            cfg["seconds_"+appearance_id(games[selected])]=std::to_string(edit_minutes*60);
            if(persist(std::move(cfg)))screen=Screen::Options;
        }
        return {};
    }
    if(screen==Screen::Settings){
        if(k.y){visual_row=0;screen=Screen::Visual;return {};}
        if(k.x){audio_row=0;screen=Screen::Audio;return {};}
        if(k.b){screen=Screen::Library;return {};}
        if(k.up)settings_cursor=(settings_cursor+4)%5;
        if(k.down)settings_cursor=(settings_cursor+1)%5;
        if(k.a||k.left||k.right){
            auto cfg=Flow::ReadSettings(Flow::kMenuCfg);
            if(settings_cursor==0){
                cfg["plus_check_updates"]=automatic_updates?"0":"1";
                if(Flow::WriteSettings(Flow::kMenuCfg,cfg))automatic_updates=!automatic_updates;
                else report(tr("Não foi possível salvar","Could not save"),tr("A preferência anterior foi mantida.","The previous preference was kept."));
            }else if(settings_cursor==1){
                cfg["language"]=english?"pt":"en";
                if(Flow::WriteSettings(Flow::kMenuCfg,cfg))english=!english;
                else report(tr("Não foi possível salvar","Could not save"),tr("A preferência anterior foi mantida.","The previous preference was kept."));
            }else if(settings_cursor==2){
                cfg["update_channel"]=beta_updates?"stable":"beta";
                if(Flow::WriteSettings(Flow::kMenuCfg,cfg))beta_updates=!beta_updates;
                else report(tr("Não foi possível salvar","Could not save"),tr("A preferência anterior foi mantida.","The previous preference was kept."));
            }else if(settings_cursor==3){
                const int next=(game_lang+(k.left?kGameLangCount-1:1))%kGameLangCount;
                cfg["game_language"]=kGameLangs[next].code;
                if(Flow::WriteSettings(Flow::kMenuCfg,cfg))game_lang=next;
                else report(tr("Não foi possível salvar","Could not save"),tr("A preferência anterior foi mantida.","The previous preference was kept."));
            }else{
                const bool next=!allow_exploit_donors;
                cfg["allow_exploit_donors"]=next?"1":"0";
                if(Flow::WriteSettings(Flow::kMenuCfg,cfg)){
                    allow_exploit_donors=next;
                    if(next){
                        report(tr("Atenção — risco ao desbloqueio","Warning — exploit risk"),
                               tr("Jogos de exploit (Civilization VII, SmileBASIC 4 e Seedsow Lullaby) agora aparecem na escolha MANUAL de doador (Y → Doador) com a marca [EXPLOIT!].\n\nEles NUNCA são escolhidos no modo automático.\n\nUse APENAS um título que você NÃO usa para ativar o desbloqueio — usar o jogo do seu exploit como doador pode afetar ou sobrescrever o save do desbloqueio!",
                                  "Exploit titles (Civilization VII, SmileBASIC 4, and Seedsow Lullaby) now appear in MANUAL donor selection (Y → Donor) marked [EXPLOIT!].\n\nThey are NEVER chosen in automatic mode.\n\nOnly pick a title you do NOT use to trigger your exploit — using your active exploit title as a donor may affect or overwrite its exploit save!"));
                    }
                }else report(tr("Não foi possível salvar","Could not save"),tr("A preferência anterior foi mantida.","The previous preference was kept."));
            }
        }
        return {};
    }
    if(screen==Screen::Message){
        if(k.a||k.b)screen=Screen::Library;
        if(k.up&&message_scroll>0)--message_scroll;
        auto count=message_lines().size();if(k.down&&message_scroll+9<count)++message_scroll;
        return {};
    }
    if(screen==Screen::Update){if(k.b)screen=Screen::Library;if(k.a)return {Action::InstallUpdate,{},{},{}};return {};}
    if(screen==Screen::Restart){if(k.a)return {Action::Restart,{},{},{}};if(k.b||k.plus)return {Action::Exit,{},{},{}};return {};}
    if(screen==Screen::UpdatePicker){
        if(k.up&&upd_cursor>0)--upd_cursor;
        if(k.down&&upd_cursor+1<int(upd_entries.size()))++upd_cursor;
        if(k.x){
            try{
                auto cfg=game_settings(games[selected]);cfg["update_path"]="";cfg["dlc_paths"]="";
                Flow::WriteSettings(games[selected].Folder()+"/game.cfg",cfg);
                report(tr("Update restaurado","Update reset"),tr("Seleção manual de update e DLC removida (voltou para detecção automática). DLC já extraído continua no cartão até re-extrair.","Manual update and DLC selection cleared (back to automatic detection). DLC already extracted stays on the card until re-extracted."));
            }catch(const std::exception& e){report(tr("Não foi possível salvar","Could not save"),e.what());}
            return {};
        }
        if(k.b){if(upd_picker=="/"||upd_picker==folder)screen=Screen::Options;else{upd_picker=parent(upd_picker);load_update_entries();}return {};}
        if(k.a&&!upd_entries.empty()){
            const std::string& item=upd_entries[upd_cursor];
            if(item.rfind("[OFF] ",0)==0){
                try{
                    auto cfg=game_settings(games[selected]);cfg["update_path"]="off";
                    if(!Flow::WriteSettings(games[selected].Folder()+"/game.cfg",cfg))throw std::runtime_error(tr("Não foi possível gravar game.cfg","Could not write game.cfg"));
                    report(tr("Update desativado","Update disabled"),tr("Este jogo será extraído sem update (apenas jogo base). Use X aqui para voltar ao automático.","This game will extract without updates (base game only). Press X here to restore automatic."));
                }catch(const std::exception& e){report(tr("Não foi possível salvar","Could not save"),e.what());}
                return {};
            }
            const bool is_dir=item.rfind("[DIR] ",0)==0;
            const std::string name=item.substr(6);
            const std::string full=(upd_picker=="/"?"":upd_picker)+"/"+name;
            if(is_dir){upd_picker=full;load_update_entries();}
            else{
                try{
                    auto cfg=game_settings(games[selected]);
                    const int role=package_role(full,games[selected].id);
                    if(role==3){report(tr("DLC de outro jogo","Another game's DLC"),name+tr("\nEste DLC não é deste jogo.","\nThis DLC belongs to another game."));return {};}
                    if(role==2){
                        auto list=picked_dlcs(games[selected]);
                        if(std::find(list.begin(),list.end(),full)==list.end())list.push_back(full);
                        std::string joined;for(const auto& one:list)joined+=(joined.empty()?"":"|")+one;
                        cfg["dlc_paths"]=joined;
                        if(cfg["update_path"]==full)cfg["update_path"]="";
                    }else cfg["update_path"]=full;
                    if(!Flow::WriteSettings(games[selected].Folder()+"/game.cfg",cfg))throw std::runtime_error(tr("Não foi possível gravar game.cfg","Could not write game.cfg"));
                    if(role==2)report(tr("DLC adicionado","DLC added"),name+tr("\nÉ extraído para o cartão (pasta aoc do jogo) ao iniciar ou em Y → Re-extrair; nada é instalado no console.","\nIt is extracted to the card (the game's aoc folder) when you launch or with Y → Re-extract; nothing is installed on the console."));
                    else report(tr("Update selecionado","Update selected"),name+tr("\nUse Y → Aplicar update / Re-extrair para instalar.","\nUse Y → Apply update / Re-extract to install."));
                }catch(const std::exception& e){report(tr("Não foi possível salvar","Could not save"),e.what());}
            }
        }
        return {};
    }
    if(screen==Screen::DeleteConfirm){
        if(k.b){screen=Screen::Options;return {};}
        const auto& g=games[selected];
        const bool has_orig=!g.path.empty(),has_prep=g.is_switch1&&sw1_extracted(g);
        std::vector<int> modes;
        if(has_orig&&has_prep)modes.push_back(0); // delete original only
        if(has_prep)modes.push_back(1);           // delete extracted game/ only
        if(has_orig)modes.push_back(2);           // delete original (+ extracted if any)
        if(modes.empty()){screen=Screen::Options;return {};}
        if(delete_cursor>=int(modes.size()))delete_cursor=int(modes.size())-1;
        if(k.up&&delete_cursor>0)--delete_cursor;
        if(k.down&&delete_cursor+1<int(modes.size()))++delete_cursor;
        if(k.a){
            try{
                const int mode=modes[delete_cursor];
                std::string derr;
                if(mode==0||mode==2){
                    if(!remove_tree_safe(std::filesystem::u8path(Flow::OnCard(g.path)),derr))throw std::runtime_error(derr);
                }
                if(mode==1||(mode==2&&has_prep)){
                    if(!remove_tree_safe(std::filesystem::u8path(Flow::OnCard(g.Folder()+"/game")),derr))throw std::runtime_error(derr);
                }
                scan();
                if(mode==0)report(tr("Arquivo original excluído","Original file deleted"),
                                  tr("Espaço liberado no cartão SD. A preparação extraída e os saves foram preservados.",
                                     "SD card space freed. The extracted game and saves were preserved."));
                else if(mode==1)report(tr("Preparação excluída","Preparation deleted"),
                                       has_orig?tr("Dados extraídos removidos. O arquivo original e os saves foram preservados.",
                                                   "Extracted data removed. The original file and saves were preserved.")
                                               :tr("Jogo removido da biblioteca. Os saves em lfs-save foram preservados.",
                                                   "Game removed from library. Saves in lfs-save were preserved."));
                else report(tr("Arquivos excluídos","Files deleted"),
                            tr("Jogo removido da biblioteca para liberar espaço no SD. Os saves foram preservados.",
                               "Game removed from library to free SD space. Saves were preserved."));
            }catch(const std::exception& e){report(tr("Não foi possível excluir","Could not delete"),e.what());}
        }
        return {};
    }
    if(screen==Screen::Donor){
        if(k.b){screen=Screen::Options;return {};}
        const int total=int(donors.size())+1; // 0 = Automatic, 1..N = installed Switch 1 titles
        if(k.up&&donor_cursor>0)--donor_cursor;
        if(k.down&&donor_cursor+1<total)++donor_cursor;
        if(k.a){
            try{
                auto cfg=game_settings(games[selected]);
                if(donor_cursor==0){cfg["donor_mode"]="auto";cfg["donor_id"]="";}
                else{
                    char hex[20];std::snprintf(hex,sizeof hex,"%016llx",static_cast<unsigned long long>(donors[donor_cursor-1].id));
                    cfg["donor_mode"]="chosen";cfg["donor_id"]=hex;
                }
                const auto path=games[selected].Folder()+"/game.cfg";
                if(!Flow::WriteSettings(path,cfg))throw std::runtime_error(tr("Não foi possível gravar game.cfg","Could not write game.cfg"));
                report(tr("Doador salvo","Donor saved"),donor_cursor==0?tr("Modo automático restaurado para este jogo.","Automatic donor restored for this game."):(std::string(tr("Doador definido: ","Donor set: "))+donors[donor_cursor-1].name));
            }catch(const std::exception& e){report(tr("Não foi possível salvar","Could not save"),e.what());}
        }
        return {};
    }
    if(screen==Screen::Memory){
        if(k.b){screen=Screen::Options;return {};}
        if(k.up||k.down)memory_cursor=1-memory_cursor;
        if(k.left||k.right){auto& v=memory_cursor==0?memory.game_mb:memory.loader_mb;v=nx2link::step_memory(v,k.right?1:-1,memory_cursor==0);}
        if(k.x)memory={};
        if(k.a){try{save_memory(games[selected],memory);report(tr("Perfil salvo","Profile saved"),tr("As reservas serão usadas ao abrir este jogo. O cache existente será mantido.","These reservations will be used when launching this game. Existing cache is preserved."));}catch(const std::exception& e){report(tr("Não foi possível salvar","Could not save"),std::string(e.what())+tr(". O perfil anterior foi preservado.",". The previous profile was preserved."));}}
        return {};
    }
    if(screen==Screen::Picker){
        if(k.up&&folder_cursor>0)--folder_cursor;
        if(k.down&&folder_cursor+1<int(dirs.size()))++folder_cursor;
        if(k.a&&!dirs.empty()){picker+=(picker=="/"?"":"/")+dirs[folder_cursor];folders();}
        if(k.b){if(picker=="/")screen=Screen::Library;else{picker=parent(picker);folders();}}
        if(k.y){folder=picker;save();scan();screen=Screen::Library;}
        return {};
    }
    if(screen==Screen::Mods){
        if(k.b){screen=Screen::Options;return {};}
        if(k.up&&mods_cursor>0)--mods_cursor;
        if(k.down&&mods_cursor+1<int(mod_entries.size()))++mods_cursor;
        if(k.a&&!mod_entries.empty()&&!games.empty()){
            mod_entries[mods_cursor].enabled=!mod_entries[mods_cursor].enabled;
            save_game_mods(games[selected]);
            return {};
        }
        if(k.x&&!games.empty()){show_mods_help(games[selected]);return {};}
        return {};
    }
    if(screen==Screen::Options){
        if(k.r3){
            edit_minutes=number(appearance,"seconds_"+appearance_id(games[selected]))/60;
            screen=Screen::PlayTime;return {};
        }
        if(k.b){screen=Screen::Library;return {};}
        if(k.x){
            draft=display_title(games[selected]);caret=draft.size();blink_start=frames;letter=0;lower_case=false;
            screen=Screen::Rename;return {};
        }
        if(k.y){open_covers();return {};}
        const int max_row=8;
        if(k.up&&cursor>0)--cursor;
        if(k.down&&cursor<max_row)++cursor;
        if(k.a){
            auto& g=games[selected];
            auto handle_mods=[&]()->Request{
                if(g.id.empty()){
                    report(tr("Mods","Mods"),tr("Abra ou prepare este jogo uma vez para identificar o Title ID e criar a pasta de mods.","Open or prepare this game once to identify its Title ID and create the mods folder."));
                    return {};
                }
                load_game_mods(g);
                if(mod_entries.empty()){
                    show_mods_help(g);
                    return {};
                }
                mods_cursor=0;
                screen=Screen::Mods;
                return {};
            };
            if(g.is_switch1){
                if(cursor==0){screen=Screen::Library;return request(Action::ListDonors);}
                if(cursor==1){screen=Screen::Library;return request(Action::Prepare);}
                if(cursor==2){
                    if(g.format!="nup"){open_update_picker();return {};}
                    if(g.id.size()>=2&&!(g.id[0]=='0'&&g.id[1]=='1')){
                        auto cfg=game_settings(g);
                        cfg.erase("force_lfs");
                        Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
                        tabs_dirty=true; g.is_switch1=false;
                        opt_debug_log=!g.id.empty()&&Flow::Exists(g.Folder()+"/debug");
                        cursor=0;
                    }
                    return {};
                }
                if(cursor==3){
                    if(!g.path.empty()||sw1_extracted(g)){delete_cursor=0;screen=Screen::DeleteConfirm;return {};}
                    return {};
                }
                if(cursor==4){screen=Screen::Library;return request(Action::Logs);}
                if(cursor==5&&!g.id.empty()){
                    auto cfg=game_settings(g);
                    if(opt_standin&&opt_sd_saves){opt_standin=true;opt_sd_saves=false;}
                    else if(opt_standin&&!opt_sd_saves){opt_standin=false;opt_sd_saves=false;}
                    else{opt_standin=true;opt_sd_saves=true;}
                    cfg["standin"]=opt_standin?"1":"0";
                    cfg["sd_saves"]=opt_sd_saves?"1":"0";
                    Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
                    return {};
                }
                if(cursor==6&&!g.id.empty()){
                    static constexpr unsigned kGpuSteps[]={0,32,64,96,128,192,256,384,512};
                    unsigned next=0;
                    for(std::size_t idx=0;idx<sizeof(kGpuSteps)/sizeof(kGpuSteps[0]);++idx){
                        if(kGpuSteps[idx]==opt_gpu_mb){next=kGpuSteps[(idx+1)%(sizeof(kGpuSteps)/sizeof(kGpuSteps[0]))];break;}
                    }
                    opt_gpu_mb=next;
                    auto cfg=game_settings(g);
                    if(opt_gpu_mb)cfg["gpu_mb"]=std::to_string(opt_gpu_mb);
                    else cfg.erase("gpu_mb");
                    Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
                    return {};
                }
                if(cursor==7)return handle_mods();
                if(cursor==8&&!g.id.empty()&&g.format!="nup"){
                    auto cfg=game_settings(g);
                    if(cfg["dlc"]=="0")cfg.erase("dlc");else cfg["dlc"]="0";
                    Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
                    return {};
                }
                if(cursor==8)return {};
                screen=Screen::Library;return {};
            }
            if(cursor==0){open_memory();return {};}
            if(cursor==5){
                if(!g.path.empty()){delete_cursor=0;screen=Screen::DeleteConfirm;return {};}
                return {};
            }
            if(cursor==6)return handle_mods();
            if(cursor==7){
                if(!g.id.empty()&&g.format=="nup"){
                    auto cfg=game_settings(g);
                    cfg["force_lfs"]="1";
                    Flow::WriteSettings(g.Folder()+"/game.cfg",cfg);
                    tabs_dirty=true; g.is_switch1=true;
                    opt_standin=(cfg["standin"]!="0");
                    opt_sd_saves=opt_standin&&(cfg["sd_saves"]!="0");
                    const unsigned long gm=cfg["gpu_mb"].empty()?0ul:std::strtoul(cfg["gpu_mb"].c_str(),nullptr,10);
                    opt_gpu_mb=(gm>=32&&gm<=512)?static_cast<unsigned>(gm):0u;
                    cursor=0;
                    report(tr("Modo alterado para LayeredFS","Switched to LayeredFS mode"),
                           english
                           ?("When to use: for .nup titles (e.g. Switch 2 Editions) that crash in the direct loader because they use Switch 1 graphics (nvdrv).\n\n"
                             "What happens on launch:\n"
                             "- N Launcher extracts exefs/ and romfs.bin to SD:/switch/n-launcher/"+g.id+"/game/ (requires extra free SD space equal to the game's size).\n"
                             "- The game launches via LayeredFS over a Switch 1 donor title (configurable in Y -> Options -> Donor).\n"
                             "- You can switch back anytime in Y -> Options -> Mode, and reclaim SD space via Delete files / preparation.")
                           :("Quando usar: para jogos .nup (ex.: Switch 2 Editions) que fecham no loader direto por usarem gráficos de Switch 1 (nvdrv).\n\n"
                             "O que acontece ao iniciar:\n"
                             "- O N Launcher extrai exefs/ e romfs.bin para SD:/switch/n-launcher/"+g.id+"/game/ (usa espaço extra no cartão SD equivalente ao tamanho do jogo).\n"
                             "- O jogo abre via LayeredFS sobre um doador de Switch 1 (ajustável em Y -> Opções -> Doador).\n"
                             "- Você pode voltar para o Loader direto quando quiser em Y -> Opções -> Modo, e liberar espaço em Excluir arquivos / preparação."));
                }
                return {};
            }
            if(cursor==8){
                if(g.id.empty()){
                    report(tr("Log detalhado (debug)","Detailed debug log"),tr("Abra ou prepare este jogo uma vez para identificar o Title ID primeiro.","Open or prepare this game once to identify its Title ID first."));
                    return {};
                }
                const auto dp=std::filesystem::u8path(Flow::OnCard(g.Folder()+"/debug"));
                std::error_code dec;
                if(opt_debug_log){
                    std::filesystem::remove(dp,dec);
                    opt_debug_log=std::filesystem::exists(dp,dec);
                }else{
                    std::filesystem::create_directories(dp.parent_path(),dec);
                    {std::ofstream out(dp,std::ios::binary);}
                    opt_debug_log=std::filesystem::exists(dp,dec);
                }
                return {};
            }
            screen=Screen::Library;return request(cursor==1?Action::Prepare:cursor==2?Action::Inspect:cursor==3?Action::Probe:cursor==4?Action::Logs:Action::None);
        }
        return {};
    }
    if(k.l3&&recent_row&&!recent.empty()){
        auto it=std::find(recent.begin(),recent.end(),selected);
        selected=it==recent.end()||++it==recent.end()?recent.front():*it;
        return {};
    }
    if(k.r3){view_row=0;screen=Screen::View;return {};}
    if(k.b&&filtered()){clear_view();return {};}
    if(k.plus)return {Action::Exit,{},{},{}};
    if(k.r){update_notice.clear();return {Action::CheckUpdate,{},{},{}};}
    if(k.l){settings_cursor=0;screen=Screen::Settings;return {};}
    // Triggers select a specific platform. At a row edge the D-pad toggles.
    const bool edge=(k.pad_left!=k.pad_right) && !k.up && !k.down &&
        (games.empty() || (k.pad_left && selected%columns==0) ||
         (k.pad_right && (selected%columns==columns-1 || selected+1==int(games.size()))));
    if(k.zl || k.zr || edge){
        if(k.zl && k.zr)return {};
        const bool target=k.zl || (!k.zr && !switch1_tab);
        if(target==switch1_tab)return {};
        const bool crossed=edge && !k.zl && !k.zr;
        const int rows=columns==3?1:2;
        const int visible_row=(selected/columns)%rows;
        switch1_tab=target;
        std::swap(selected,other_selection);
        if(tabs_dirty)scan();
        else{
            games.swap(other_games);
            selected=std::min(selected,std::max(0,int(games.size())-1));
        }
        refresh_recent();
        // Keep the destination page, entering from the opposite side.
        // A short last page may only have its top row.
        if(crossed && !games.empty()){
            const int page=selected/(rows*columns)*(rows*columns);
            const int row=page+visible_row*columns<int(games.size())
                ?page+visible_row*columns:page;
            selected=k.pad_right?row:std::min(row+columns,int(games.size()))-1;
        }
        return {};
    }
    if(k.minus){picker=Flow::IsFolder(folder)?folder:"/";folders();screen=Screen::Picker;return {};}
    if(k.x){
        if(games.empty())scan();
        else{edit_row=0;from_edit=true;screen=Screen::Edit;}
        return {};
    }
    if(games.empty())return {};
    if(k.right&&selected+1<int(games.size()))++selected;
    if(k.left&&selected>0)--selected;
    if(k.down)selected=std::min(selected+columns,int(games.size())-1);
    if(k.up)selected=std::max(0,selected-columns);
    if(k.y){
        from_edit=false;badge_flags.clear();
        screen=Screen::Options;cursor=0;
        const auto& g=games[selected];
        load_game_mods(g);
        if(!g.id.empty()&&g.is_switch1){
            auto gcfg=game_settings(g);
            opt_standin=(gcfg["standin"]!="0");
            opt_sd_saves=opt_standin&&(gcfg["sd_saves"]!="0");
            const unsigned long gm=gcfg["gpu_mb"].empty()?0ul:std::strtoul(gcfg["gpu_mb"].c_str(),nullptr,10);
            opt_gpu_mb=(gm>=32&&gm<=512)?static_cast<unsigned>(gm):0u;
        }else{opt_standin=true;opt_sd_saves=true;opt_gpu_mb=0;}
        opt_debug_log=!g.id.empty()&&Flow::Exists(g.Folder()+"/debug");
    }
    if(k.a){
        const auto& g=games[selected];
        if(!g.error.empty()){report(tr("Não foi possível abrir","Could not open"),g.error);return {};}
        if(animate_before_launch){
            report("","",true);
            start_launch_animation();
            opening=true;
            return {};
        }
        return prepare_selected();
    }
    return {};
}
Request Menu::prepare_selected(){
        const auto& g=games[selected];
        if(!g.id.empty()){
            auto gcfg=game_settings(g);
            if(gcfg.find("mods_enabled")==gcfg.end()){
                load_game_mods(g);
                if(!mod_entries.empty())save_game_mods(g);
            }
        }
        if(g.is_switch1)return request(Action::LaunchSw1);
        return request(Action::Launch);
}
// Full-screen preparation animation. Time is sampled, never waited on.
namespace {
    static constexpr unsigned char logo_alpha[]={
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,6,6,7,5,5,7,6,5,
        6,7,5,5,7,5,6,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,6,5,5,6,6,4,5,6,5,4,6,6,4,4,7,6,5,4,13,5,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,19,209,227,224,226,225,225,226,225,224,225,226,225,225,226,225,222,231,202,10,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,86,238,221,224,226,226,224,225,226,224,224,225,
        225,224,225,226,225,219,235,188,8,0,0,56,84,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,241,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,134,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,1,0,101,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,238,39,0,0,0,86,123,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,16,223,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,252,40,0,1,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,82,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,250,51,0,0,53,55,136,159,52,61,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,86,172,251,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,182,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,2,41,116,208,255,255,255,255,255,255,255,255,255,255,255,255,255,78,0,7,0,107,143,188,205,151,152,9,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,38,197,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,86,0,3,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,99,249,255,255,255,255,255,255,
        255,255,255,255,101,0,3,0,0,0,0,98,123,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,0,1,206,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,225,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,2,0,0,86,255,255,255,255,255,255,255,254,255,128,0,3,0,0,0,5,0,102,123,0,5,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,5,0,67,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,136,0,2,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,188,255,255,255,255,255,
        255,255,156,0,1,0,0,0,0,0,0,10,11,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,9,222,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,251,43,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,1,0,111,255,255,255,255,255,255,183,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,1,0,187,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,183,0,1,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,72,255,255,255,255,255,
        205,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,152,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,84,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,1,0,48,255,255,255,255,225,18,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,129,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,223,9,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,36,252,255,255,241,39,
        0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,116,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,134,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,27,244,255,253,62,0,5,0,8,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,110,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,250,
        42,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,25,240,255,83,0,10,
        0,92,103,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,108,255,255,
        255,255,255,255,105,149,255,255,255,255,255,255,255,255,255,255,183,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,22,250,115,0,8,0,51,255,96,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,82,15,255,255,255,255,255,255,255,255,255,255,
        255,86,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,35,131,0,6,0,31,
        230,255,90,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,118,0,154,255,255,255,255,255,255,255,255,255,255,221,9,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,3,0,0,0,14,216,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,126,0,33,244,255,255,255,255,255,255,255,255,
        255,255,134,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,198,255,
        253,255,93,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,138,0,0,131,255,255,255,255,255,255,255,255,255,255,250,41,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,172,255,255,255,255,93,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,150,0,0,16,231,255,255,255,255,255,255,255,
        255,255,255,181,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,145,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,157,0,6,0,102,255,255,255,255,255,255,255,255,255,255,255,85,0,3,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,121,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,168,0,1,0,0,200,255,255,255,255,255,255,
        255,255,255,255,218,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,20,238,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,178,0,0,1,0,62,255,255,255,255,255,255,255,255,255,255,255,134,0,1,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,24,241,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,185,0,1,0,2,0,165,255,255,255,255,255,
        255,255,255,255,255,250,41,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,189,0,1,0,0,0,29,241,255,255,255,255,255,255,255,255,255,255,181,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,196,0,0,0,0,3,0,118,255,255,255,255,
        255,255,255,255,255,255,255,87,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,203,0,1,0,0,0,0,3,212,255,255,255,255,255,255,255,255,255,255,221,9,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,205,0,0,0,0,0,2,0,70,255,255,255,
        255,255,255,255,255,255,255,255,132,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,208,0,0,0,0,0,0,1,0,171,255,255,255,255,255,255,255,255,255,255,252,42,0,1,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,209,0,0,0,0,0,0,1,0,32,243,255,
        255,255,255,255,255,255,255,255,255,179,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,210,0,0,0,0,0,0,0,3,0,122,255,254,255,255,255,255,255,255,255,255,255,82,0,3,0,0,0,
        0,0,0,0,0,0,0,0,0,0,23,242,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,212,0,0,0,0,0,0,0,0,0,2,215,
        255,255,255,255,255,255,255,255,255,255,222,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,22,241,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,216,1,0,0,0,0,0,0,0,2,0,74,255,255,255,255,255,255,255,255,255,255,255,143,0,1,0,0,
        0,0,0,0,0,0,0,0,0,0,22,240,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,220,5,0,0,0,0,0,0,0,0,1,0,
        174,255,255,255,255,255,255,255,255,254,255,156,0,0,0,0,0,0,0,0,0,0,0,0,0,0,20,238,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,221,6,0,0,0,0,0,0,0,0,1,0,35,248,255,255,255,255,255,255,254,255,183,0,0,3,0,0,
        0,0,0,0,0,0,0,0,0,0,18,236,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,223,7,0,0,0,0,0,0,0,0,0,2,
        0,126,255,255,255,255,255,255,255,204,6,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,16,233,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,225,9,0,0,0,0,0,0,0,0,0,0,0,5,220,255,255,255,255,255,222,22,0,3,0,124,21,0,
        0,0,0,0,0,0,0,0,0,0,13,230,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,225,10,0,0,0,0,0,0,0,0,0,0,
        2,0,79,255,255,255,255,241,40,0,6,0,126,255,129,0,1,0,0,0,0,0,0,0,0,0,11,228,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,227,11,0,0,0,0,0,0,0,0,0,0,0,0,0,174,255,255,253,64,0,9,0,98,255,255,251,40,
        0,1,0,0,0,0,0,0,0,0,9,226,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,229,12,0,0,0,0,0,0,0,0,0,0,
        0,0,0,37,252,255,86,0,10,0,76,255,255,254,255,178,0,0,0,0,0,0,0,0,0,0,8,224,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,230,14,0,0,0,0,0,0,0,0,0,0,0,0,1,0,138,129,0,9,0,52,249,255,255,255,255,255,
        83,0,3,0,0,0,0,0,0,0,6,223,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,231,15,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,1,0,3,0,29,234,255,255,255,255,255,255,222,7,0,0,0,0,0,0,0,0,3,220,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,233,16,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,10,213,255,254,255,255,255,255,255,
        255,134,0,2,0,0,0,0,0,0,1,216,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,235,18,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,12,195,255,255,255,255,255,255,255,255,255,250,41,0,1,0,0,0,0,0,0,213,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,236,20,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,41,251,255,255,255,255,255,255,255,255,
        255,255,181,0,0,0,0,0,0,0,0,210,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,237,20,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,2,0,131,255,255,255,255,255,255,255,255,255,255,255,81,0,2,0,0,0,0,0,209,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,238,21,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,9,222,255,255,255,255,255,255,255,
        255,255,255,221,8,0,0,0,0,0,0,204,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,239,22,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,2,0,88,255,255,255,255,255,255,255,255,255,255,255,129,0,3,0,0,0,0,195,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,239,21,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,186,255,255,255,255,255,255,
        255,255,255,255,248,38,0,1,0,0,0,190,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,239,21,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,1,0,44,253,255,255,255,255,255,255,255,255,255,255,176,0,0,0,0,0,185,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,240,22,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,138,255,255,255,255,255,
        255,255,255,255,255,255,75,0,2,1,0,178,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,240,23,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,12,223,255,255,255,255,255,255,255,255,255,255,208,0,0,2,0,168,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,240,23,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,89,255,255,255,255,
        255,255,255,255,255,255,255,109,0,6,0,159,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,239,22,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,187,255,255,255,255,255,255,255,255,255,255,233,15,0,0,153,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,239,21,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,49,253,255,255,
        255,255,255,255,255,255,255,255,133,0,0,144,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,240,22,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,3,0,143,255,255,255,255,255,255,255,255,255,255,243,30,0,134,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,240,23,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,14,228,255,
        255,255,255,255,255,255,255,254,255,147,0,128,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,238,22,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,2,0,94,255,255,255,255,255,255,255,255,255,255,250,10,107,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,255,241,21,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,191,
        255,255,255,255,255,255,255,255,255,255,121,77,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,255,255,157,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,51,255,255,255,255,255,255,255,255,255,255,235,187,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,
        255,255,255,184,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,
        142,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,255,255,209,7,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,17,232,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,254,
        255,224,23,0,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,
        0,97,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,107,255,255,242,45,0,6,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,195,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,105,255,253,
        66,0,6,0,85,31,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        1,0,53,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,2,0,105,255,86,0,10,0,76,240,26,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,150,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,125,132,0,
        9,0,51,250,245,26,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,19,237,255,255,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,34,0,1,0,29,232,255,245,33,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,103,255,255,255,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,
        10,210,255,255,255,43,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,197,255,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,190,255,255,255,255,61,0,1,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,59,255,255,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,170,
        255,255,255,255,255,97,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,3,0,155,255,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,139,255,255,255,255,255,255,166,0,5,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,22,236,255,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,0,113,255,255,
        255,255,255,255,255,251,37,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,3,0,105,255,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,5,0,90,255,255,255,255,255,255,255,255,255,208,19,0,0,1,1,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,201,255,255,255,255,255,255,255,
        255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,65,253,255,255,255,
        255,255,255,255,255,255,255,231,111,23,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,3,0,60,255,255,255,255,255,255,255,255,255,94,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,2,0,41,242,255,255,255,255,255,255,255,255,255,255,255,255,255,243,185,74,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,160,255,255,255,255,255,255,
        255,255,93,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,18,220,255,253,255,255,255,
        255,255,255,255,255,255,255,254,253,255,255,163,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,23,237,255,255,255,255,255,254,255,93,0,2,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,23,219,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,163,0,2,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,111,255,255,255,255,255,
        255,255,95,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,51,118,98,104,103,103,103,103,
        103,103,103,103,103,103,103,103,103,101,111,64,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,2,164,193,186,187,187,185,198,67,0,1,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,2,2,2,2,2,
        2,2,2,2,2,2,2,2,2,2,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    };

void draw_header_logo(Canvas& c){
    // Average the four source samples per pixel to retain the diagonal cuts.
    for(int y=0;y<56;++y)for(int x=0;x<56;++x){
        const auto* p=logo_alpha+224*y+2*x;
        const int a=(p[0]+p[1]+p[112]+p[113]+2)/4;
        if(a){auto& dst=c.Data()[(6+y)*c.Width()+26+x];dst=blend_ui(dst,white,a);}
    }
}
    // One symmetric quarter of the glow, sampled every two pixels.
    // Precompute falloff once, then change just the palette during loading.
    struct Halo {
        unsigned char level[160][260];
        Halo(){
            for(int v=0;v<160;++v)for(int u=0;u<260;++u){
                const float x=2.f*u,y=2.f*v;
                const float dx=std::max(0.f,x-146),dy=std::max(0.f,y-41);
                const float d=std::max(0.f,std::sqrt(dx*dx+dy*dy)-34);
                const float k=.22f*std::exp(-d/10)+.46f*std::exp(-d/41)
                              +.32f*std::exp(-x*x/73000-y*y/24300);
                level[v][u]=static_cast<unsigned char>(255*k+.5f);
            }
        }
    };
    const Halo& cached_halo(){
        static const Halo halo;
        return halo;
    }
void warm_launch_art(){(void)cached_halo();}
void draw_launch_mark(Canvas& c,int ms,bool dots=true){
    const auto base=MakeColor(6,10,21);
    const auto teal=MakeColor(51,232,218),coral=MakeColor(255,100,112);
    const auto shell=MakeColor(235,242,252),glass=MakeColor(12,54,70);
    auto ramp=[](int time,int begin,int duration){
        const float t=std::clamp(float(time-begin)/duration,0.f,1.f);
        return t*t*(3.f-2.f*t);
    };
    const int y=std::clamp(329+int(15*(1-ramp(ms,0,230)))+int(4*(ramp(ms,515,65)-ramp(ms,580,105))),320,399);
    // Only clear outside the 1040 x 640 halo, which fully paints its own rows.
    auto* dst=c.Data();
    std::fill_n(dst,(y-320)*1280,base);
    std::fill(dst+(y+320)*1280,dst+720*1280,base);
    for(int r=y-320;r<y+320;++r){
        std::fill_n(dst+r*1280,120,base);
        std::fill_n(dst+r*1280+1160,120,base);
    }
    const auto& halo=cached_halo();
    const float breathe=.5f+.5f*std::cos(((ms%2350)-590)*6.2831853f/2350);
    const float flash=ramp(ms,405,185)-ramp(ms,590,390);
    const float strength=ramp(ms,30,480)*(.48f+.23f*breathe+.33f*flash);
    u32 palette[256];
    for(int i=0;i<256;++i){
        const float a=i*strength/255;
        palette[i]=MakeColor(6+int(86*a+.5f),10+int(185*a+.5f),21+int(234*a+.5f));
    }
    for(int v=0;v<160;++v){
        auto* top=c.Data()+(y-2*v-2)*c.Width()+120;
        auto* bottom=c.Data()+(y+2*v)*c.Width()+120;
        for(int u=0;u<260;++u){
            const auto col=palette[halo.level[v][u]];
            const int i=u*2;
            top[518-i]=top[519-i]=top[520+i]=top[521+i]=col;
            bottom[518-i]=bottom[519-i]=bottom[520+i]=bottom[521+i]=col;
        }
        std::copy_n(top,1040,top+c.Width());
        std::copy_n(bottom,1040,bottom+c.Width());
    }
    // Center display and the user's split N+ monogram.
    c.FillRoundRect(517,y-75,246,150,14,shell);
    c.FillRoundRect(525,y-67,230,134,8,glass);
    static_assert(sizeof(logo_alpha)==112*112);
    const int reveal=int(112*ramp(ms,80,315));
    for(int j=0;j<112;++j)for(int i=0;i<reveal;++i){
        const unsigned a=logo_alpha[j*112+i];
        if(a)c.Data()[(y+j-56)*c.Width()+584+i]=MakeColor(12+243*a/255,54+201*a/255,70+185*a/255);
    }
    for(int sign:{-1,1}){
        const int start=sign<0?65:145;
        const int impact=start+420;
        const int offset=int(99*(1-ramp(ms,start,420))+5*(ramp(ms,impact,55)-ramp(ms,impact+55,90)));
        const int x=640+sign*(157+offset);
        const int cy=y-sign*int(24*(1-ramp(ms,start,385)));
        const auto ink=sign<0?teal:coral;
        c.FillRoundRect(x-27,cy-75,54,150,26,ink);
        c.FillRect(sign<0?x:x-27,cy-75,27,150,ink);
        const int stick=cy+sign*31;
        c.FillRoundRect(x-15,stick-15,30,30,15,base);
        c.FillRoundRect(x-9,stick-9,18,18,9,ink);
        for(int d:{-1,1}){
            c.FillRoundRect(x-4,cy-sign*31+d*10-4,8,8,4,base);
            c.FillRoundRect(x+d*10-4,cy-sign*31-4,8,8,4,base);
        }
        if(ms>=impact && ms<impact+190){
            const float p=ramp(ms,impact,190);
            for(int ray=-1;ray<=1;++ray)
                for(int j=0;j<int(17*(1-p));++j){
                    const int r=37+int(34*p)+j;
                    c.FillRect(x+sign*r-1,cy+ray*r/2-1,3,3,ink);
                }
        }
    }
    if(!dots)return;
    // The dots continue while slower games prepare.
    for(int i=0;i<3;++i){
        const int phase=(ms+1200-135*i)%1200;
        const float k=ramp(phase,0,175)-ramp(phase,175,240);
        const int r=4+int(2.5f*k);
        c.FillRoundRect(640+(i-1)*26-r,463-int(6*k)-r,2*r,2*r,r,
            MakeColor(68+int(30*k),85+int(148*k),109+int(110*k)));
    }
}
}
void Menu::start_launch_animation(){
    launch_active=true;
    launch_origin=std::chrono::steady_clock::now();
}

namespace {
void storage_bar(Canvas& c,double fraction){
    const auto color=fraction<.05?MakeColor(255,100,112):
                     fraction<.15?MakeColor(255,187,74):accent;
    const int used=std::clamp(int(100*(1-fraction)+.5),0,100);
    c.FillRoundRect(919,693,100,7,3,line);
    if(used)c.FillRoundRect(919,693,used,7,std::min(3,used/2),color);
}
int focus_border(int ms){
    if(ms>=180)return 5;
    const float p=std::max(0,ms)/180.f;
    return 3+int(2*p+2.6f*std::sin(p*3.14159265f)+.5f);
}
}
void Menu::draw_launch_clean(Canvas& c){
    const auto elapsed=std::chrono::steady_clock::now()-launch_origin;
    draw_launch_mark(c,int(std::min<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(),2000000000)),false);
}
// A single cached library frame keeps scanning, decoding and text layout
// out of the timed section. Reuse the ordinary menu transition buffer.
void Menu::begin_intro(Canvas& c){
    if(speed==3||screen!=Screen::Library||working||launch_active)return;
    use_palette();
    try{
        draw_page(c,false);
        previous.assign(c.Data(),c.Data()+1280*720);
    }catch(const std::bad_alloc&){previous.clear();return;}
    intro_active=true;
    intro_origin=std::chrono::steady_clock::now();
}
bool Menu::draw_intro(Canvas& c,bool skip){
    if(!intro_active)return false;
    const float t=std::chrono::duration<float>(std::chrono::steady_clock::now()-intro_origin).count();
    if(skip||t>=1.5f||screen!=Screen::Library||working||launch_active){
        intro_active=false;
        previous.clear();
        last_focus=-1;
        return false;
    }
    render_intro(c,t);
    return true;
}
void Menu::render_intro(Canvas& c,float t){
    struct Art {
        unsigned char alpha[336*336]{};
        float falloff[1025]{};
        Art(){
            unsigned pos=0;
            for(unsigned i=0;i<sizeof(intro_alpha_runs);i+=2){
                std::fill_n(alpha+pos,intro_alpha_runs[i],intro_alpha_runs[i+1]);
                pos+=intro_alpha_runs[i];
            }
            for(int i=0;i<=1024;++i)falloff[i]=std::exp(-i*i/65536.f);
        }
        float bell(float x)const{return falloff[std::min(1024,int(std::abs(x)*256))];}
    };
    static const Art art;
    const auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
    const auto weight=[](float a){return unsigned(256*std::clamp(a,0.f,1.f));};
    const float fade=smooth(t/.305f),end=smooth((t-1.07f)/.43f);
    const float z=smooth((t-.86f)/.60f);
    const float side=56+(276+10*smooth(t/.65f))*(1-z)*(1-z);
    const float cx=640-586*z,cy=360-326*z-370*z*(1-z);
    const float pulse=art.bell((t-.765f)/.114f),sweep=(t-.306f)/.455f*1.48f-.77f;
    const u32 navy=MakeColor(10,15,32);
    c.Clear(navy);
    const float glow=(1-end)*fade*(.55f+.19f*pulse);
    if(glow>0){
        u32 shades[65];
        for(int i=0;i<=64;++i)shades[i]=blend_ui(navy,MakeColor(11,33,59),weight(glow*i/64));
        for(int y=0;y<720;++y){
            const float row=64*art.bell((y-360)/231.f);
            for(int x=0;x<1280;++x)c.Data()[1280*y+x]=shades[int(row*art.bell((x-640)/302.f))];
        }
    }
    if(end>0){
        const unsigned w=weight(end);
        for(int i=0;i<1280*720;++i)c.Data()[i]=blend_ui(c.Data()[i],previous[i],w);
    }
    const u32 ink=blend_ui(MakeColor(248,250,255),white,weight(end));
    for(int y=std::max(0,int(cy-side/2));y<std::min(720,int(cy+side/2+1));++y){
        const float v=(y+.5f-cy)/side;
        for(int x=std::max(0,int(cx-side/2));x<std::min(1280,int(cx+side/2+1));++x){
            const float u=(x+.5f-cx)/side;
            if(std::abs(u)>.49f||std::abs(v)>.49f)continue;
            auto& dst=c.Data()[1280*y+x];
            u32 color=ink;
            if(t<1.06f){
                const float along=u-.89f*v-sweep,cross=u+.89f*v-.001f;
                const float energy=art.bell(along/.165f);
                const float shine=pulse*art.bell((u-.322f)/.081f)*art.bell((v+.32f)/.081f);
                const float extent=std::abs(u-.89f*v);
                const float line=energy*art.bell(cross/.006f)*smooth((.68f-extent)/.11f);
                const float aura=energy*art.bell(cross/.097f)*smooth((.79f-extent)/.18f);
                dst=blend_ui(dst,MakeColor(16,203,255),weight(fade*(.58f*aura+.86f*shine)));
                dst=blend_ui(dst,MakeColor(147,255,255),weight(line*.98f));
                color=blend_ui(ink,MakeColor(50,223,255),weight(.87f*art.bell(along/.084f)+shine*.52f));
            }
            const float sx=167.5f+336*u,sy=167.5f+336*v;
            const int ix=int(sx),iy=int(sy);
            const float dx=sx-ix,dy=sy-iy;
            const auto* p=art.alpha+336*iy+ix;
            float a=(1-dy)*((1-dx)*p[0]+dx*p[1])+dy*((1-dx)*p[336]+dx*p[337]);
            if(side<140){
                const int r=side<84?2:1;
                a=(a+p[-336*r-r]+p[-336*r+r]+p[336*r-r]+p[336*r+r])*.2f;
            }
            if(a>0)dst=blend_ui(dst,color,weight(a*fade/255));
        }
    }
}
void Menu::draw_page(Canvas& c,bool header){
    ++frames;
    if(launch_active && working && screen==Screen::Message){
        const int ms=int(std::min<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-launch_origin).count(),2000000000));
        draw_launch_mark(c,ms);
        if(ms>1500 && progress>=0.f && progress<=1.f){
            c.FillRoundRect(490,528,300,4,2,line);
            const int width=int(300*progress);
            if(width>=4)c.FillRoundRect(490,528,width,4,2,accent);
        }
        text(c,42,678,cancel?tr("Cancelando…","Canceling…"):tr("B  Cancelar","B  Cancel"),17,muted);
        return;
    }
    if(wall.empty())c.Clear(bg);
    else std::copy(wall.begin(),wall.end(),c.Data());
    const bool editing=screen==Screen::Edit||screen==Screen::Move;
    if(header)draw_header_logo(c);
    text(c,395,44,"ZL",17,muted);
    text(c,470,46,"Switch 1",23,switch1_tab?white:muted);
    text(c,660,46,"Switch 2",23,switch1_tab?muted:white);
    text(c,823,44,"ZR",17,muted);
    c.FillRoundRect(switch1_tab?466:656,56,103,6,3,accent);
    const std::time_t now=std::time(nullptr);
    if(const auto* clock_time=std::localtime(&now)){
        char buf[24]{};
        if(std::strftime(buf,sizeof buf,"%H:%M",clock_time))text(c,1170,46,buf,22,white);
    }
    if(recent_row&&!editing&&!recent.empty()&&!filtered()){
        text(c,32,114,tr("L3  Recentes","L3  Recent"),18,accent);
        for(int i=0;i<int(recent.size());++i){
            const int x=171+i*213;
            const bool active=selected==recent[i];
            c.FillRoundRect(x,86,202,40,10,active?accent:panel);
            text(c,x+11,112,fit(display_title(games[recent[i]]),180,16),16,active?bg:white);
        }
    }else{
    text(c,32,121,switch1_tab?"Switch 1":"Switch 2",37,white);
    text(c,217,119,std::to_string(games.size())+tr(" jogos"," games"),21,muted);
    }
    if(!editing){
        std::string summary=sort_mode?sort_label():"";
        if(hidden_only)summary+=tr("  Ocultos","  Hidden games");
        if(played_only)summary+=tr("  Jogados","  Played only");
        if(favorites_only)summary+=tr("  Favoritos","  Favorites");
        if(active_group)summary+="  "+group_name(active_group);
        if(!query.empty())summary+="  / "+query;
        if(filtered())summary=std::string(tr("B Limpar  ","B Clear  "))+summary;
        if(!recent_row||recent.empty()||filtered())text(c,348,119,fit(summary,468,16),16,accent);
        text(c,830,119,tr("R3  Biblioteca","R3  Library"),16,white);
        text(c,998,119,tr("L  Ajustes","L  Settings"),16,muted);
    }
    if(games.empty()&&filtered()){
        text(c,155,270,tr("Nenhum resultado nesta aba","No matches on this tab"),32,white);
        text(c,155,328,tr("B  Limpar filtros     ZL / ZR  Trocar aba","B  Clear filters     ZL / ZR  Switch tabs"),21,accent);
    }else if(games.empty()){
        text(c,155,260,tr("Nenhum jogo nesta aba","No games in this tab"),36);
        text(c,155,305,tr("ZL para Switch 1, ZR para Switch 2.","Press ZL for Switch 1 or ZR for Switch 2."),22,muted);
        text(c,155,344,tr("Arquivos completos e pastas com partes 00, 01… são aceitos.","Single files and split folders (00, 01…) are supported."),18,muted);
        c.FillRoundRect(155,387,260,52,12,accent);text(c,174,421,tr("−  Escolher pasta","−  Choose folder"),22,bg);
    }else{
        const int cols=editing?4:columns,count=cols==3?3:2*cols;
        const int side=editing?196:cols==3?376:cols==6?182:212;
        const auto focus_now=std::chrono::steady_clock::now();
        if(last_focus!=selected || last_tab!=switch1_tab){
            last_focus=selected;
            last_tab=switch1_tab;
            focus_start=focus_now;
        }
        const auto elapsed_ms=std::chrono::duration_cast<std::chrono::milliseconds>(focus_now-focus_start).count();
        const int ring=screen==Screen::Library?focus_border(int(std::min<long long>(180,elapsed_ms))):5;
        const int page=selected/count*count;
        text(c,editing?800:1178,119,std::to_string(1+page/count)+" / "+std::to_string((games.size()+count-1)/count),16,muted);
        for(int i=page;i<std::min(page+count,int(games.size()));++i){
            const auto& g=games[i];
            const int x=editing?32+(i-page)%cols*218:32+((i-page)%cols*1216+608)/cols-side/2;
            const int y=(cols==3?174:143)+(i-page)/cols*(editing?249:250);
            const bool focus=i==selected;
            const std::string key=g.id.empty()?g.path:g.id;
            auto [it,added]=icons.try_emplace(key);
            auto& cached=it->second;
            const int normal=columns==3?376:columns==6?182:212;
            if(added||cached.size!=normal){
                Image original{};
                const auto custom=appearance.find("cover_"+appearance_id(g));
                const bool loaded=custom!=appearance.end()&&read_cover(custom->second,original);
                if(!loaded&&!g.id.empty())Images::LoadFile(Flow::OnCard(std::string(Flow::kCache)+"/"+g.id+".jpg"),original,256);
                cached.size=normal;
                cached.library=scale_cover(original,normal);
                cached.editor=scale_cover(original,196);
            }
            const auto& pixels=editing?cached.editor:cached.library;
            const int pad=focus?ring:5;
            c.FillRoundRect(x-pad,y-pad,side+2*pad,side+2*pad,7+pad,focus?accent:line);
            if(!pixels.empty())paint_cover(c,pixels,x,y,side,8);
            else{
                c.FillRect(x,y,side,side,panel);
                text(c,x+side/2-31,y+side/2+15,"N+",43,accent);
            }
            if(!g.error.empty()){
                c.FillRoundRect(x+6,y+6,30,30,10,MakeColor(255,171,123));
                text(c,x+18,y+28,"!",20,bg);
            }
            if(appearance.count("fav_"+appearance_id(g))){
                favorite_star(c,x+side-20,y+20);
            }
            if(focus&&screen==Screen::Library){
                if(reflection&&!pixels.empty()){
                    for(int j=0;j<18;++j)for(int u=4;u<side-4;++u){
                        auto& dst=c.Data()[(y+side+pad+j)*c.Width()+x+u];
                        dst=blend_ui(dst,pixels[(side-1-j)*side+u],unsigned(2*(18-j)));
                    }
                }
                draw_title(c,x,y+side+27,side-61,display_title(g),elapsed_ms);
            }else text(c,x,y+27+side,fit(display_title(g),side,18),18,focus?white:muted);
            if(focus && screen==Screen::Library){
                const auto id=g.path+"|"+g.id;
                auto entry=badge_flags.try_emplace(id,0u);
                if(entry.second){
                    const auto embedded=embedded_counts(g);
                    bool dlc=!g.dlc_paths.empty()||embedded.addons>0;
                    bool upd=!g.update_path.empty()||embedded.updates>0||has_nup_update_version(g);
                    // Read once per selection and never change settings while drawing.
                    if(g.format!="nup"&&!g.id.empty()){
                        auto cfg=Flow::ReadSettings(g.Folder()+"/game.cfg");
                        if(cfg["dlc"]=="0")dlc=false;
                        else if(!dlc){
                            std::istringstream paths(cfg["dlc_paths"]);
                            std::string path;
                            while(std::getline(paths,path,'|')){
                                if(!path.empty()&&Flow::Exists(path)){dlc=true;break;}
                            }
                        }
                        const auto& update=cfg["update_path"];
                        if(update=="off")upd=false;
                        else if(!upd&&!update.empty())upd=Flow::Exists(update);
                    }
                    entry.first->second=(dlc?1u:0u)|(upd?2u:0u);
                }
                status_icon(c,x+side-44,y+side+20,true,(entry.first->second&1u)!=0);
                status_icon(c,x+side-13,y+side+20,false,(entry.first->second&2u)!=0);
            }
        }
        // Evict only off-page artwork, never the page being drawn.
        for(auto it=icons.begin();icons.size()>(columns==3?9u:18u) && it!=icons.end();){
            bool visible=false;
            for(int i=page;i<std::min(page+count,int(games.size()));++i){
                const auto& g=games[i];
                if(it->first==(g.id.empty()?g.path:g.id)){visible=true;break;}
            }
            if(visible)++it;
            else it=icons.erase(it);
        }
    }
    if(editing){
        const auto& g=games[selected];
        const bool fav=appearance.count("fav_"+appearance_id(g))!=0;
        c.FillRoundRect(906,89,354,536,23,panel);
        text(c,930,144,tr("Editar jogo","Edit game"),32,white);
        text(c,930,186,fit(display_title(g),304,21),21,muted);
        c.FillRect(930,209,306,2,MakeColor(101,114,137));
        const char* rows[]={tr("Renomear","Rename"),tr("Alterar capa","Change thumbnail"),
            tr("Mover jogo","Move game"),
            fav?tr("Remover dos favoritos","Remove favorite"):tr("Favoritar","Add to favorites"),
            switch1_tab?tr("Mover para Switch 2","Move to Switch 2"):tr("Mover para Switch 1","Move to Switch 1"),tr("Coleções","Collections")};
        for(int i=0;i<6;++i){
            const int y=216+52*i;
            const auto ink=edit_row==i?bg:white;
            if(i==edit_row)c.FillRoundRect(918,y,330,48,12,accent);
            if(i<5)edit_symbol(c,946,y+26,i,ink);
            else{c.FillRoundRect(935,y+18,23,16,3,ink);c.FillRect(936,y+15,10,5,ink);}
            text(c,974,y+34,fit(rows[i],260,20),20,ink);
        }
        c.FillRect(930,531,305,1,line);
        if(screen==Screen::Move){
            text(c,930,570,tr("Direcional para mover","D-pad to move"),17,accent);
            text(c,930,600,std::to_string(selected+1)+" / "+std::to_string(games.size()),16,muted);
        }else{
            text(c,930,568,hidden_only?tr("Y  Reexibir jogo","Y  Unhide game"):tr("Y  Ocultar jogo","Y  Hide game"),18,accent);
            text(c,930,600,tr("X  Recarregar biblioteca","X  Refresh library"),17,muted);
        }
        text(c,930,691,screen==Screen::Move?tr("B  Cancelar     A  Salvar","B  Cancel     A  Save"):tr("B  Voltar     A  Selecionar","B  Back     A  Select"),20,white);
        return;
    }
    if(!update_notice.empty())text(c,34,662,fit(update_notice,1210,15),15,muted);
    c.FillRect(32,671,1216,1,line);
    text(c,34,704,tr("A  Jogar","A  Play"),18,accent);
    text(c,160,704,games.empty()?tr("X  Recarregar","X  Refresh"):tr("X  Editar jogo","X  Edit game"),18,white);
    text(c,358,704,tr("Y  Opções","Y  Options"),18,white);
    text(c,542,704,tr("−  Pasta","−  Folder"),18,muted);
    text(c,715,704,tr("R  Atualizações","R  Updates"),18,muted);
    if(storage.total_bytes){
        storage_bar(c,double(storage.free_bytes)/double(storage.total_bytes));
        char free_label[48]{};
        const double gb=storage.free_bytes/1073741824.0;
        std::snprintf(free_label,sizeof free_label,gb<10?"%.1f GB":"%.0f GB",gb);
        text(c,1031,703,fit(std::string(free_label)+tr(" livres"," free"),130,16),16,muted);
    }else text(c,974,703,tr("SD indisponível","SD unavailable"),16,muted);
    text(c,1170,704,tr("+  Sair","+  Exit"),18,muted);
    if(screen!=Screen::Library){
        c.FillRect(0,0,1280,720,MakeColor(0,0,0,185));
        if(screen==Screen::Options)c.FillRoundRect(238,65,805,590,22,panel);
        else c.FillRoundRect(238,126,805,476,22,panel);
        if(screen==Screen::Audio||screen==Screen::View||screen==Screen::Groups||screen==Screen::RemoveGroup){
            view_draw(c);
        }else if(screen==Screen::Stats)draw_stats(c);
        else if(screen==Screen::RGB){
            const char* channels[]={tr("Vermelho","Red"),tr("Verde","Green"),tr("Azul","Blue")};
            text(c,273,181,tr("Cor personalizada","Custom accent"),26);
            c.FillRoundRect(845,149,155,45,10,MakeColor(rgb[0],rgb[1],rgb[2]));
            for(int i=0;i<3;++i){
                int y=247+76*i;
                text(c,280,y,channels[i],20,i==rgb_row?accent:white);
                c.FillRoundRect(452,y-17,400,12,6,line);
                c.FillRoundRect(452+rgb[i]*390/255,y-23,12,24,5,i==rgb_row?accent:muted);
                text(c,904,y,std::to_string(rgb[i]),19,white);
            }
            text(c,280,499,tr("Esq / Dir  1     L / R  16","Left / Right  1     L / R  16"),18,muted);
            text(c,280,559,tr("B  Cancelar       A  Salvar","B  Cancel       A  Save"),18,accent);
        }else if(screen==Screen::PlayTime){
            text(c,276,183,tr("Tempo de jogo estimado","Estimated play time"),28);
            text(c,276,235,fit(display_title(games[selected]),710,22),22,muted);
            text(c,276,327,duration_text(edit_minutes*60),46,accent);
            text(c,276,393,tr("Até reabrir o menu. Pode incluir pausas.","Measured until you reopen N+. May include time away."),18,muted);
            text(c,276,458,tr("Cima / baixo   Horas      Esq / dir   Minutos","Up / Down   Hours      Left / Right   Minutes"),20);
            text(c,276,556,tr("X  Zerar      B  Cancelar      A  Salvar","X  Reset      B  Cancel      A  Save"),18,accent);
        }else if(screen==Screen::Visual){
            const char* colors[]={tr("Menta","Mint"),tr("Azul","Blue"),tr("Lilás","Lilac"),"Coral",tr("Ouro","Gold"),tr("Ciano","Cyan"),"RGB"};
            const char* rates[]={tr("Lenta","Slow"),tr("Normal","Normal"),tr("Rápida","Fast"),tr("Não","Off")};
            auto on=[&](bool v){return v?tr("Sim","On"):tr("Não","Off");};
            const auto it=appearance.find("wall");
            const std::string values[]={light?tr("Claro","Light"):tr("Escuro","Dark"),colors[tint],
                it==appearance.end()?tr("Padrão","Default"):wall.empty()?tr("Indisponível","Unavailable"):it->second,on(blur),on(reflection),on(recent_row),rates[speed]};
            const char* names[]={tr("Tema","Theme"),tr("Cor de destaque","Accent color"),tr("Imagem de fundo","Background"),tr("Desfoque","Background blur"),tr("Reflexos","Cover reflections"),tr("Recentes","Recently played row"),tr("Transições","Menu transition speed")};
            text(c,274,183,tr("Aparência","Appearance"),28);
            for(int i=0;i<7;++i){
                const int y=199+i*44;
                c.FillRoundRect(265,y,750,40,10,i==visual_row?accent:bg);
                text(c,284,y+27,names[i],18,i==visual_row?bg:white);
                text(c,632,y+27,fit(values[i],357,17),17,i==visual_row?bg:white);
            }
            text(c,277,534,visual_row==2?wall_dir:tr("A na cor para editar RGB","Press A on Accent color to edit RGB"),16,muted);
            text(c,277,565,tr("Esq / Dir  Alterar      B  Voltar","Left / Right  Change      B  Back"),18,accent);
        }else if(screen==Screen::Settings){
            text(c,270,170,tr("Ajustes do aplicativo","App settings"),26);
            text(c,594,168,"N Launcher+ 0.7.3  ·  garza-eng / davidkalil10",15,muted);
            const char* s_labels[]={
                tr("Verificar atualizações ao abrir","Check for updates on startup"),
                tr("Idioma do menu / Language","Menu language / Idioma"),
                tr("Canal de atualização","Update channel"),
                tr("Idioma dos jogos (Switch 2)","Game language (Switch 2)"),
                tr("Doador manual de exploit (SW1)","Manual exploit donor (SW1)")
            };
            const char* gl_val=english?kGameLangs[game_lang].en:kGameLangs[game_lang].pt;
            const char* s_values[]={
                automatic_updates?tr("Ativada","Enabled"):tr("Desativada","Disabled"),
                english?"English":"Português",
                beta_updates?tr("Testes (Beta)","Test (Beta)"):tr("Estável","Stable"),
                gl_val,
                allow_exploit_donors?tr("Permitido (risco!)","Allowed (risk!)"):tr("Bloqueado","Blocked")
            };
            c.FillRect(269,192,744,2,line);
            c.FillRect(269,192,104,3,accent);
            for(int i=0;i<5;++i){
                int y=214+i*47;
                c.FillRoundRect(265,y,750,38,9,settings_cursor==i?accent:bg);
                text(c,283,y+26,s_labels[i],18,settings_cursor==i?bg:white);
                text(c,785,y+26,fit(s_values[i],215,16),16,settings_cursor==i?bg:accent);
            }
            const char* s_help=settings_cursor==0
                ?tr("Ao abrir o N Launcher, consulta se existe uma nova versão. Você confirma antes de baixar e instalar. A opção R continua disponível.",
                    "Checks for a new release when N Launcher starts. You confirm before anything is downloaded or installed. R remains available anytime.")
                :settings_cursor==1
                ?tr("Altera o idioma da interface do N Launcher entre Português e English. A preferência é salva automaticamente.",
                    "Switches the N Launcher interface language between Português and English. Your choice is saved automatically.")
                :settings_cursor==2
                ?tr("Estável instala apenas releases públicas. Testes (Beta) permite baixar builds de teste (beta-latest) direto pelo R sem afetar usuários estáveis.",
                    "Stable installs public releases only. Test (Beta) lets you install rolling test builds (beta-latest) via R without affecting stable users.")
                :settings_cursor==3
                ?tr("Força o idioma informado aos jogos Switch 2 (.nup) mesmo com o console em inglês (ex.: CivSwitch). Sistema mantém o idioma padrão do console.",
                    "Overrides the language reported to Switch 2 (.nup) games even when the console is in English (e.g., CivSwitch). System keeps the console default.")
                :tr("Permite listar jogos de exploit (Civ VII, SmileBASIC 4, Seedsow) na escolha MANUAL de doador. Nunca são usados no automático. Risco de afetar o desbloqueio!",
                    "Allows exploit titles (Civ VII, SmileBASIC 4, Seedsow) in MANUAL donor selection. Never used automatically. Risk of affecting your exploit save!");
            int y=469;for(const auto& row:WrapLines(font,s_help,16,720)){text(c,273,y,row,16,muted);y+=23;}
            text(c,273,578,tr("A  Alterar       Y  Aparência       X  Som       B  Voltar","A  Change       Y  Appearance       X  Sound       B  Back"),18,accent);
        }else if(screen==Screen::Picker){
            text(c,270,171,tr("Onde estão seus jogos?","Where are your games?"),28);text(c,270,207,fit(picker,730,16),16,accent);
            if(dirs.empty())text(c,273,274,tr("Nenhuma subpasta. Y seleciona esta pasta.","No subfolders. Press Y to use this folder."),19,muted);
            int first=folder_cursor/6*6;
            for(int i=first;i<std::min(first+6,int(dirs.size()));++i){int y=229+(i-first)*47;c.FillRoundRect(265,y,750,42,8,i==folder_cursor?highlight:panel);text(c,282,y+28,fit(dirs[i],705,19),19,i==folder_cursor?accent:white);}
            text(c,274,574,tr("A  Abrir   ·   B  Voltar   ·   Y  Usar esta pasta","A  Open   ·   B  Back   ·   Y  Use this folder"),18,accent);
        }else if(screen==Screen::Rename){
            text(c,266,172,typing==1?tr("Pesquisar","Search"):typing?tr("Nome da coleção","Collection name"):tr("Renomear jogo","Rename title"),26);
            text(c,782,170,tr("X  Cancelar","X  Cancel"),17,muted);
            c.FillRoundRect(265,189,750,54,10,bg);
            // Keep text on both sides of the insertion point visible.
            std::size_t left=caret,right=caret;
            int budget=680;
            while(left>0||right<draft.size()){
                bool expanded=false;
                if(left){
                    const auto p=prev_char(draft,left);
                    const int w=int(font.Measure(draft.substr(p,left-p),22));
                    if(w<=budget){left=p;budget-=w;expanded=true;}
                }
                if(right<draft.size()){
                    const auto p=next_char(draft,right);
                    const int w=int(font.Measure(draft.substr(right,p-right),22));
                    if(w<=budget){right=p;budget-=w;expanded=true;}
                }
                if(!expanded)break;
            }
            const auto before=draft.substr(left,caret-left);
            const int x=300+int(font.Measure(before,22));
            if(left)text(c,272,224,"…",22,muted);
            if(right<draft.size())text(c,983,224,"…",22,muted);
            text(c,300,224,before,22,white);
            if(!typing&&draft.empty())text(c,310,223,tr("Salvar vazio restaura o título original","Save blank to restore the original title"),18,muted);
            else text(c,x+4,224,draft.substr(caret,right-caret),22,white);
            if((frames-blink_start)%60<36)c.FillRect(x,200,3,30,accent);
            const auto chars=keyboard_chars(lower_case);
            for(int i=0;i<50;++i){
                const int x=266+i%10*75,y=257+i/10*48;
                c.FillRoundRect(x,y,68,41,8,i==letter?accent:bg);
                const std::string ch(1,chars[i]);
                text(c,x+(68-int(font.Measure(ch,21)))/2,y+28,ch,21,i==letter?bg:white);
            }
            text(c,270,530,tr("A  Digitar     Y  Espaço     B  Apagar     L3  Aa","A  Type     Y  Space     B  Backspace     L3  Aa"),18,white);
            text(c,270,571,typing==1?tr("L / R  Cursor     −  Limpar     +  Buscar","L / R  Move cursor     −  Clear     +  Search"):tr("L / R  Mover cursor     −  Limpar     +  Salvar","L / R  Move cursor     −  Clear     +  Save"),19,accent);
        }else if(screen==Screen::Cover){
            text(c,266,170,tr("Alterar capa","Change cover"),26);
            text(c,266,202,covers_dir,16,accent);
            const int first=cover_index/6*6;
            for(int i=first;i<=int(cover_files.size())&&i<first+6;++i){
                const int y=223+(i-first)*46;
                c.FillRoundRect(265,y,446,40,9,cover_index==i?highlight:bg);
                const std::string label=i?cover_files[i-1]:std::string(tr("Restaurar original","Restore original"));
                text(c,281,y+27,fit(label,410,17),17,cover_index==i?accent:white);
            }
            c.FillRoundRect(737,222,278,278,14,bg);
            if(!preview.empty())paint_cover(c,preview,748,233,256);
            else text(c,757,367,cover_index?tr("Imagem inválida","Invalid image"):tr("Sem capa","No cover"),17,muted);
            text(c,270,531,tr("PNG/JPG quadrado (256 / 512 / 1024). Mantenha a imagem no cartão SD.","Square PNG/JPG (256 / 512 / 1024). Keep the image on your SD card."),16,muted);
            text(c,270,574,tr("A  Aplicar     X  Recarregar     B  Voltar","A  Apply     X  Refresh     B  Back"),18,accent);
        }else if(screen==Screen::Options){
            const auto& g=games[selected];
            const bool packed=g.format=="nup";
            const std::string upd=packed?std::string{}:effective_update(g);
            const auto dlcs=packed?std::vector<std::string>{}:game_dlcs(g);
            const bool dlc_off=!packed && dlc_is_off(g);
            const bool update_off=!packed && upd.empty() && update_is_disabled(g);
            std::string version=file_version(g,tr("Não informada","Not reported"));
            bool extracted_version=false;
            if(g.is_switch1&&sw1_extracted(g)){
                nx2link::Sw1ExtractInfo ex;
                if(nx2link::read_extracted_sw1_info(std::filesystem::u8path(Flow::OnCard(g.Folder()+"/game")),ex)&&!ex.version.empty()){
                    version=ex.version;
                    extracted_version=true;
                }
            }
            std::string update_text=tr("Nenhum","None");
            std::string dlc_text=std::to_string(dlcs.size())+tr(" encontrado(s)"," found");
            if(packed){
                const auto counts=embedded_counts(g);
                const auto label=[&](unsigned n)->std::string{
                    if(!g.error.empty())return tr("Indisponível","Unavailable");
                    if(!n)return tr("Não listado","Not listed");
                    return std::to_string(n)+tr(" no NUP"," in NUP");
                };
                update_text=label(counts.updates);
                if(has_nup_update_version(g))update_text=g.update_version;
                else if(!counts.updates && g.error.empty() && !g.update_path.empty())
                    update_text=tr("Selecionado","Selected");
                else if(!counts.updates && g.error.empty())update_text=tr("Não confirmada","Unconfirmed");
                dlc_text=label(counts.addons);
            }else{
                if(update_off)update_text=tr("Desativado","Disabled");
                else if(!upd.empty())update_text=upd==g.update_path&&!g.update_version.empty()
                    ?std::string("v")+g.update_version:std::string(tr("Selecionado","Selected"));
                if(dlc_off)dlc_text=tr("Desativado","Disabled");
            }
            text(c,266,106,fit(display_title(g),320,22),22,white);
            text(c,598,104,last_date(number(appearance,"last_"+appearance_id(g)),english),14,accent);
            text(c,798,104,fit(g.id,216,15),15,muted);
            c.FillRoundRect(265,121,750,131,14,bg);
            const auto field=[&](int col,int row,const std::string& label,const std::string& value){
                const int x=281+col*185,y=145+row*59;
                text(c,x,y,label,14,muted);
                text(c,x,y+25,fit(value,171,16),16,white);
            };
            field(0,0,tr("Plataforma","Platform"),g.is_switch1?"Switch 1":"Switch 2");
            std::string format=g.format;
            for(char& ch:format)ch=static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            field(1,0,tr("Formato","Format"),format);
            field(2,0,tr("Tamanho do arquivo","File size"),g.size?Flow::HumanSize(g.size):tr("Desconhecido","Unknown"));
            field(0,1,extracted_version?tr("Versão extraída","Extracted version"):tr("Versão do arquivo","File version"),version);
            field(1,1,tr("Atualização","Update"),update_text);
            field(2,1,"DLC",dlc_text);
            const auto id=appearance_id(g);
            field(3,0,tr("Aberturas","Launches"),std::to_string(number(appearance,"runs_"+id)));
            field(3,1,tr("Tempo est.  R3","Est. play time  R3"),duration_text(number(appearance,"seconds_"+id)));
            std::string row_str[9];
            const int nrows=9;
            int active_mods=0;
            for(const auto& m:mod_entries)if(m.enabled)++active_mods;
            const std::string mods_row=!mod_entries.empty()
                ?(active_mods>0
                    ?(std::string("Mods: ")+std::to_string(active_mods)+" / "+std::to_string(mod_entries.size())+tr(" ativos…"," active…"))
                    :(std::string(tr("Mods: Nenhum ativo (","Mods: None active ("))+std::to_string(mod_entries.size())+tr(" disp.)…"," avail.)…")))
                :tr("Mods: Configurar pasta / ver instruções…","Mods: Set up folder / view instructions…");
            if(g.is_switch1){
                row_str[0]=tr("Doador (LayeredFS)","Donor title (LayeredFS)");
                row_str[1]=!upd.empty()
                    ?(std::string(tr("Aplicar update","Apply update"))+(g.update_version.empty()?"":(" v"+g.update_version))+tr(" / Re-extrair"," / Re-extract"))
                    :tr("Extrair jogo sem iniciar","Extract game without launching");
                row_str[2]=g.format=="nup"
                    ?((g.id.size()>=2&&!(g.id[0]=='0'&&g.id[1]=='1'))
                        ?tr("Modo: LayeredFS (voltar p/ Loader direto)","Mode: LayeredFS (switch to Direct loader)")
                        :(std::string("Update: ")+update_text))
                    :!upd.empty()
                    ?(std::string(tr("Update: ","Update: "))+basename_of(upd))
                    :(update_off?std::string(tr("Update: Desativado (alterar)","Update: Disabled (change)"))
                      :std::string(tr("Selecionar update ou DLC manualmente (.nsp/.nsz)","Select update or DLC manually (.nsp/.nsz)")));
                row_str[3]=tr("Excluir arquivos / preparação…","Delete files / preparation…");
                row_str[4]=tr("Ver registros da última operação","View last operation logs");
                row_str[5]=!opt_standin
                    ?tr("Stand-in + Saves no SD: Desativado","Stand-in + SD saves: Off")
                    :opt_sd_saves
                    ?tr("Stand-in + Saves no SD: Ativado","Stand-in + SD saves: On")
                    :tr("Stand-in: Ativado · Saves: Troca doador","Stand-in: On · Saves: Swap donor");
                row_str[6]=opt_gpu_mb
                    ?(std::string(tr("Memória GPU (LayeredFS): ","GPU memory (LayeredFS): "))+std::to_string(opt_gpu_mb)+tr(" MB (Avançado)"," MB (Advanced)"))
                    :tr("Memória GPU (LayeredFS): Automático","GPU memory (LayeredFS): Automatic");
                row_str[7]=mods_row;
                const std::string found=dlcs.empty()?std::string(tr(" (nenhum encontrado)"," (none found)"))
                                                    :(" ("+std::to_string(dlcs.size())+tr(" encontrado"," found")+(dlcs.size()>1?tr("s",""):"")+")");
                row_str[8]=g.format=="nup"?(std::string("DLC: ")+dlc_text)
                          :dlc_off?std::string(tr("DLC: Desligado (jogar sem DLC)","DLC: Off (play without DLC)"))+found
                          :std::string(tr("DLC: Ligado (extrair e usar)","DLC: On (extract and use)"))+found;
            }else{
                row_str[0]=tr("Memória por jogo","Per-game memory");
                row_str[1]=tr("Preparar e verificar jogo","Prepare and verify game");
                row_str[2]=tr("Conferir integridade do índice","Inspect index integrity");
                row_str[3]=tr("Testar carregador da sessão","Test session loader");
                row_str[4]=tr("Ver registros da última operação","View last operation logs");
                row_str[5]=tr("Excluir arquivo (.nup)…","Delete file (.nup)…");
                row_str[6]=mods_row;
                row_str[7]=tr("Modo: Loader direto (trocar p/ LayeredFS)","Mode: Direct loader (switch to LayeredFS)");
                row_str[8]=opt_debug_log
                    ?tr("Log detalhado (debug): Ligado","Detailed debug log: On")
                    :tr("Log detalhado (debug): Desligado","Detailed debug log: Off");
            }
            const int rstep=nrows>8?35:39;
            const int rh=nrows>8?31:34;
            const int rty=nrows>8?21:23;
            const int rtop=265;
            const int rfs=nrows>8?16:17;
            for(int i=0;i<nrows;++i){int y=rtop+i*rstep;c.FillRoundRect(265,y,750,rh,9,cursor==i?highlight:bg);text(c,284,y+rty,fit(row_str[i],710,rfs),rfs,cursor==i?accent:white);}
            text(c,272,622,tr("X  Renomear     Y  Alterar capa","X  Rename title     Y  Change cover"),18,accent);
            text(c,760,622,tr("A  Selecionar    B  Voltar","A  Select    B  Back"),17,muted);
        }else if(screen==Screen::Mods){
            const auto& g=games[selected];
            std::string sub=g.title+(g.id.empty()?"":(" · "+g.id));
            text(c,270,175,tr("Mods do jogo","Game mods"),28);text(c,270,210,fit(sub,730,17),17,muted);
            int first=mods_cursor/6*6;
            for(int i=first;i<std::min(first+6,int(mod_entries.size()));++i){
                int y=232+(i-first)*47;
                const auto& m=mod_entries[i];
                const std::string label=(m.enabled?"[X] ":"[ ] ")+(m.name=="."?std::string(tr("Mods (pasta raiz)","Mods (root folder)")):m.name);
                c.FillRoundRect(265,y,750,41,8,i==mods_cursor?highlight:bg);
                text(c,284,y+27,fit(label,710,18),18,i==mods_cursor?accent:(m.enabled?white:muted));
            }
            text(c,272,564,tr("A  Ativar/Desativar   ·   X  Instruções   ·   B  Voltar","A  Toggle   ·   X  Instructions   ·   B  Back"),17,muted);
        }else if(screen==Screen::UpdatePicker){
            text(c,270,171,tr("Selecionar update ou DLC (.nsp / .nsz)","Select update or DLC (.nsp / .nsz)"),26);
            text(c,270,204,fit(upd_picker,730,15),15,accent);
            if(upd_entries.empty())text(c,273,274,tr("Nenhum .nsp/.nsz ou subpasta aqui.","No .nsp/.nsz or subfolders here."),19,muted);
            int first=upd_cursor/6*6;
            for(int i=first;i<std::min(first+6,int(upd_entries.size()));++i){
                int y=229+(i-first)*47;
                c.FillRoundRect(265,y,750,42,8,i==upd_cursor?highlight:bg);
                text(c,282,y+28,fit(upd_entries[i],705,18),18,i==upd_cursor?accent:white);
            }
            text(c,273,574,tr("A  Selecionar/Abrir  ·  X  Automático  ·  B  Voltar","A  Select/Open  ·  X  Automatic  ·  B  Back"),17,accent);
        }else if(screen==Screen::DeleteConfirm){
            const auto& g=games[selected];
            const bool is_nup=g.format=="nup"&&!g.is_switch1;
            const bool has_orig=!g.path.empty(),has_prep=g.is_switch1&&sw1_extracted(g);
            std::vector<std::pair<std::string,std::string>> opts;
            if(has_orig&&has_prep)opts.push_back({tr("Excluir arquivo original (.nsp/.xci/.nsz)","Delete original file (.nsp/.xci/.nsz)"),
                                                  tr("Mantém a preparação extraída pronta para jogar.","Keeps the extracted game ready to play.")});
            if(has_prep)opts.push_back({tr("Excluir preparação (dados extraídos)","Delete preparation (extracted data)"),
                                        has_orig?tr("Libera espaço e mantém o arquivo original.","Frees space and keeps the original file.")
                                                :tr("Remove o jogo da biblioteca.","Removes the game from the library.")});
            if(has_orig)opts.push_back({has_prep?tr("Excluir original + preparação","Delete original + preparation")
                                                :(is_nup?tr("Excluir arquivo (.nup)","Delete file (.nup)")
                                                        :tr("Excluir arquivo original (.nsp/.xci/.nsz)","Delete original file (.nsp/.xci/.nsz)")),
                                        tr("Remove o jogo da biblioteca para liberar espaço.","Removes the game from the library to free space.")});
            text(c,270,175,tr("Excluir arquivos do jogo","Delete game files"),28);
            text(c,270,210,fit(g.title,730,18),18,accent);
            for(int i=0;i<int(opts.size());++i){
                int y=240+i*74;
                c.FillRoundRect(265,y,750,62,10,delete_cursor==i?MakeColor(88,40,40):bg);
                text(c,284,y+28,fit(opts[i].first,710,19),19,delete_cursor==i?MakeColor(255,171,123):white);
                text(c,284,y+50,fit(opts[i].second,710,15),15,muted);
            }
            text(c,273,490,is_nup?tr("Os seus saves (save/) são sempre preservados.","Your saves (save/) are always preserved.")
                                 :tr("Os seus saves (lfs-save) são sempre preservados.","Your saves (lfs-save) are always preserved."),17,muted);
            text(c,273,574,tr("A  Confirmar exclusão   ·   B  Cancelar","A  Confirm delete   ·   B  Cancel"),18,MakeColor(255,171,123));
        }else if(screen==Screen::Donor){
            text(c,270,170,tr("Título doador (Switch 1)","Donor title (Switch 1)"),26);
            text(c,270,198,fit(games[selected].title,730,16),16,muted);
            if(!donor_reqs.empty())text(c,270,222,fit(donor_reqs,730,15),15,accent);
            const int total=int(donors.size())+1;
            const int first=donor_cursor/6*6;
            for(int i=first;i<std::min(first+6,total);++i){
                int y=242+(i-first)*46;
                std::string label=i==0?tr("Automático (recomendado)","Automatic (recommended)"):donors[i-1].name;
                c.FillRoundRect(265,y,750,40,8,i==donor_cursor?highlight:bg);
                text(c,284,y+27,fit(label,705,19),19,i==donor_cursor?accent:white);
            }
            text(c,273,574,tr("A  Selecionar doador   ·   B  Voltar","A  Select donor   ·   B  Back"),18,accent);
        }else if(screen==Screen::Memory){
            text(c,270,175,tr("Memória por jogo","Per-game memory"),28);text(c,270,210,fit(games[selected].title,730,18),18,muted);
            const char* labels[]={tr("Memória do jogo","Game memory"),tr("Reserva do carregador","Loader reservation")};
            for(int i=0;i<2;++i){int y=242+i*73;auto value=i==0?memory.game_mb:memory.loader_mb;std::string shown=value?std::to_string(value)+" MiB":tr("Automático","Automatic");
                c.FillRoundRect(265,y,750,61,10,memory_cursor==i?highlight:bg);text(c,284,y+39,labels[i],22,memory_cursor==i?accent:white);text(c,782,y+39,shown,20,accent);}
            std::string help=memory_cursor==0
                ?tr("Limite informado ao jogo na abertura. Valores altos demais podem impedir o início. Automático mantém o padrão.","Memory limit reported to the game at launch. Values too high may prevent startup. Automatic keeps the default.")
                :tr("Reserva inicial para módulos e leituras. Reservar demais reduz o espaço disponível ao jogo. Automático inicia com 1536 MiB e devolve o excedente.","Initial reservation for modules and reads. Reserving too much reduces space available to the game. Automatic starts with 1536 MiB and returns unused memory.");
            int y=433;for(const auto& line:WrapLines(font,help,18,720)){text(c,273,y,line,18,muted);y+=28;}
            text(c,273,574,tr("Esq/Dir  Ajustar  ·  A  Salvar  ·  X  Auto  ·  B  Cancelar","Left/Right  Adjust  ·  A  Save  ·  X  Auto  ·  B  Cancel"),16,accent);
        }else if(screen==Screen::Update){
            text(c,270,179,tr("Atualizar N Launcher","Update N Launcher"),28);text(c,273,238,std::string(tr("Versão base: ","Base version: "))+NX2LINK_VERSION,22,muted);text(c,273,278,std::string(tr("Nova versão: ","New version: "))+update_version,24,accent);text(c,273,320,"Download: "+Flow::HumanSize(update_size),20,muted);
            text(c,273,398,tr("O aplicativo será verificado antes da instalação.","The application will be verified before installation."),19);text(c,273,432,tr("Jogos, cache, perfis e saves serão mantidos.","Games, cache, profiles and saves will be preserved."),19,muted);text(c,273,574,tr("A  Baixar e atualizar   ·   B  Cancelar","A  Download and update   ·   B  Cancel"),18,accent);
        }else if(screen==Screen::Restart){
            text(c,270,180,tr("Atualização instalada","Update installed"),28);text(c,273,252,tr("Reabra o N Launcher para usar a nova versão.","Reopen N Launcher to use the new version."),22);text(c,273,300,tr("A versão anterior fica preservada até a confirmação.","The previous version is kept until confirmed."),18,muted);text(c,273,574,tr("A  Reabrir agora   ·   B  Voltar ao hbmenu","A  Reopen now   ·   B  Return to hbmenu"),18,accent);
        }else{
            text(c,270,180,fit(title,730,28),28);
            auto lines=message_lines();int y=228;auto first=working&&lines.size()>9?lines.size()-9:message_scroll;
            for(std::size_t j=first;j<std::min(first+9,lines.size());++j){text(c,272,y,lines[j],19,muted);y+=29;}
            if(working){c.FillRoundRect(272,527,732,8,4,line);
                int x=progress<0?272+int((frames%90)/90.0f*530):272;
                int width=progress<0?202:int(732*std::clamp(progress,0.0f,1.0f));
                c.FillRoundRect(x,527,width,8,4,accent);text(c,272,574,cancel?tr("Cancelando na próxima etapa segura…","Canceling at the next safe step…"):tr("B  Cancelar ao concluir a etapa atual","B  Cancel after current step"),17,muted);}
            else text(c,272,574,lines.size()>9?tr("A / B  Voltar   ·   Direcional  Rolar texto","A / B  Back   ·   D-pad  Scroll text"):tr("A / B  Voltar à biblioteca","A / B  Back to library"),18,accent);
        }
    }
}
}
