// SPDX-License-Identifier: GPL-2.0-or-later
// N Launcher frontend. Uses the nx2-flow/Toronja software canvas; upstream notices are preserved.
#include "gui.hpp"
#include "images.h"
#include "nx2link/sw1_container.hpp"
#include "nx2link/version.hpp"
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <stdexcept>

namespace nlauncher {
using namespace SwitchFrontend::Ui;
namespace {
const u32 bg=MakeColor(10,15,32),panel=MakeColor(29,37,57),line=MakeColor(43,54,70);
const u32 white=MakeColor(238,244,250),muted=MakeColor(144,162,184),accent=MakeColor(80,226,184);
constexpr int columns=5;
// Rasterize once at 208 x 208 samples, then reuse the 26 x 26 tiles.
struct StatusTiles {
    static constexpr int side=26;
    u32 pixels[2][2][side][side]{};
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
            const auto mix=[hits](int base,int ink){return (base*(64-hits)+ink*hits+32)/64;};
            pixels[type][0][j][i]=MakeColor(mix(10,112),mix(15,125),mix(32,141));
            pixels[type][1][j][i]=MakeColor(mix(10,255),mix(15,255),mix(32,255));
        }
    }
};
void status_icon(Canvas& c,int x,int y,bool puzzle,bool active){
    static const StatusTiles tiles;
    const auto& tile=tiles.pixels[puzzle][active];
    for(int j=0;j<StatusTiles::side;++j)
        for(int i=0;i<StatusTiles::side;++i)
            c.Data()[(y-13+j)*c.Width()+x-13+i]=tile[j][i];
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
        constexpr int pts[][2]={{0,-11},{3,-4},{11,-3},{5,2},{7,10},{0,6},{-7,10},{-5,2},{-11,-3},{-3,-4},{0,-11}};
        for(int i=0;i<10;++i)stroke(pts[i][0],pts[i][1],pts[i+1][0],pts[i+1][1]);
    }
}
void image(Canvas& c,const Image& i,int x,int y,int w,int h,int radius=0){
    if(i.Empty())return;
    for(int dy=0;dy<h;++dy){
        const int d=std::max(0,radius-1-std::min(dy,h-1-dy));
        int inset=0;
        while(inset<radius && (radius-inset)*(radius-inset)+d*d>radius*radius)++inset;
        for(int dx=inset;dx<w-inset;++dx)
            c.Data()[(y+dy)*c.Width()+x+dx]=i.px[(dy*i.h/h)*i.w+dx*i.w/w];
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
        Images::LoadFile(Flow::OnCard(std::string(covers_dir)+"/"+name),out,256);
        if(!out.Empty()&&out.w==out.h)return true;
    }catch(const std::exception&){}
    out=Image{};
    return false;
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
    preview=Image{};
    screen=from_edit?Screen::Edit:Screen::Options;
}
bool Menu::persist(Flow::Settings changed){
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
        report(tr("Não foi possível salvar","Could not save"),e.what());
        return false;
    }
}
// Library-only classifications never modify the format or launch mode.
bool Menu::first_tab(const Flow::Game& g)const{
    const auto it=appearance.find("tab_"+appearance_id(g));
    return it==appearance.end()?g.is_switch1:it->second=="1";
}
void Menu::sort_shelf(std::vector<Flow::Game>& shelf)const{
    auto rank=[this](const Flow::Game& g){
        const auto it=appearance.find("rank_"+appearance_id(g));
        return it==appearance.end()?~0ul:std::strtoul(it->second.c_str(),nullptr,10);
    };
    std::stable_sort(shelf.begin(),shelf.end(),[&](const auto& a,const auto& b){return rank(a)<rank(b);});
}
void Menu::relocate(int to){
    if(to<0||to>=int(games.size())||to==selected)return;
    auto b=games.begin();
    if(to<selected)std::rotate(b+to,b+selected,b+selected+1);
    else std::rotate(b+selected,b+selected+1,b+to+1);
    selected=to;
}
void Menu::show_cover(){
    preview=Image{};
    if(cover_index>0)read_cover(cover_files[cover_index-1],preview);
    else{
        const auto& g=games[selected];
        if(!g.id.empty())Images::LoadFile(Flow::OnCard(std::string(Flow::kCache)+"/"+g.id+".jpg"),preview,256);
    }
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
    appearance=Flow::ReadSettings(custom_file);
    if(appearance.empty()&&!Flow::Exists(custom_file))
        appearance=Flow::ReadSettings(std::string(custom_file)+".bak");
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
    other_games.clear();
    tabs_dirty=false;
    badge_flags.clear();
    auto dest=games.begin();
    for(auto it=games.begin();it!=games.end();++it){
        if(first_tab(*it)!=switch1_tab)other_games.push_back(std::move(*it));
        else{
            if(dest!=it)*dest=std::move(*it);
            ++dest;
        }
    }
    games.erase(dest,games.end());
    sort_shelf(games);sort_shelf(other_games);
    selected=std::min(selected,std::max(0,int(games.size())-1));
    icons.clear();
}
std::string Menu::game_language_code()const{
    return (game_lang>=0&&game_lang<kGameLangCount)?std::string(kGameLangs[game_lang].code):std::string{};
}
void Menu::start(){auto cfg=Flow::ReadSettings(Flow::kMenuCfg);automatic_updates=cfg["check_updates"]!="0";startup_check_pending=automatic_updates;english=cfg["language"]=="en";beta_updates=cfg["update_channel"]=="beta";allow_exploit_donors=cfg["allow_exploit_donors"]=="1";game_lang=find_game_lang(cfg["game_language"]);if(cfg.count("games")&&Flow::IsFolder(cfg["games"]))folder=cfg["games"];scan();}
void Menu::folders(){dirs=Flow::ListFolders(picker);dirs.erase(std::remove_if(dirs.begin(),dirs.end(),[](const std::string& s){auto tail=s.size()>=4?s.substr(s.size()-4):"";std::transform(tail.begin(),tail.end(),tail.begin(),[](unsigned char c){return std::tolower(c);});return tail==".nup"||tail==".nsp"||tail==".nsz"||tail==".xci";}),dirs.end());folder_cursor=0;}
std::vector<std::string> Menu::message_lines(){
    std::vector<std::string> lines;std::istringstream input(detail);std::string paragraph;
    while(std::getline(input,paragraph)){auto wrapped=WrapLines(font,paragraph,19,720);if(wrapped.empty())lines.emplace_back();else lines.insert(lines.end(),wrapped.begin(),wrapped.end());}
    return lines;
}
void Menu::report(std::string t,std::string d,bool b,float f){title=std::move(t);detail=std::move(d);if(!working||!b)cancel=false;working=b;progress=f;message_scroll=0;screen=Screen::Message;}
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
Request Menu::update(Keys k){
    if(working){if(k.b)cancel=true;return {};}
    if(screen==Screen::Edit){
        if(k.b){screen=Screen::Library;return {};}
        if(k.x){screen=Screen::Library;scan();return {};}
        if(k.up)edit_row=(edit_row+4)%5;
        if(k.down)edit_row=(edit_row+1)%5;
        if(!k.a)return {};
        const auto& g=games[selected];
        if(edit_row==0){
            draft=display_title(g);letter=0;lower_case=false;screen=Screen::Rename;
        }else if(edit_row==1)open_covers();
        else if(edit_row==2){move_start=selected;screen=Screen::Move;}
        else{
            auto changed=appearance;
            const auto id=appearance_id(g);
            if(edit_row==3){
                const auto key="fav_"+id;
                if(changed.count(key))changed.erase(key);else changed[key]="1";
                persist(std::move(changed));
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
        if(k.x){screen=from_edit?Screen::Edit:Screen::Options;return {};}
        if(k.plus){
            auto first=draft.find_first_not_of(" ");
            save_appearance(false,first==std::string::npos?std::string{}:draft.substr(first,draft.find_last_not_of(" ")-first+1));
            return {};
        }
        if(k.left)letter=(letter+49)%50;
        if(k.right)letter=(letter+1)%50;
        if(k.up)letter=(letter+40)%50;
        if(k.down)letter=(letter+10)%50;
        if(k.l3)lower_case=!lower_case;
        if(k.minus)draft.clear();
        if(k.b&&!draft.empty()){
            auto i=draft.size()-1;
            while(i>0&&(static_cast<unsigned char>(draft[i])&0xc0)==0x80)--i;
            draft.resize(i);
        }
        if(draft.size()<96){
            if(k.y)draft+=' ';
            else if(k.a)draft+=keyboard_chars(lower_case)[letter];
        }
        return {};
    }
    if(screen==Screen::Cover){
        if(k.b){preview=Image{};screen=from_edit?Screen::Edit:Screen::Options;return {};}
        if(k.x){open_covers();return {};}
        const int old=cover_index;
        const int last=static_cast<int>(cover_files.size());
        if(k.up)cover_index=cover_index?cover_index-1:last;
        if(k.down)cover_index=cover_index==last?0:cover_index+1;
        if(k.left)cover_index=std::max(0,cover_index-6);
        if(k.right)cover_index=std::min(last,cover_index+6);
        if(cover_index!=old)show_cover();
        if(k.a&&(cover_index==0||!preview.Empty()))
            save_appearance(true,cover_index?cover_files[cover_index-1]:std::string{});
        return {};
    }
    if(screen==Screen::Settings){
        if(k.b){screen=Screen::Library;return {};}
        if(k.up)settings_cursor=(settings_cursor+4)%5;
        if(k.down)settings_cursor=(settings_cursor+1)%5;
        if(k.a||k.left||k.right){
            auto cfg=Flow::ReadSettings(Flow::kMenuCfg);
            if(settings_cursor==0){
                cfg["check_updates"]=automatic_updates?"0":"1";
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
    if(screen==Screen::Update){if(k.b)screen=Screen::Library;if(k.a)return {Action::InstallUpdate,{},{}};return {};}
    if(screen==Screen::Restart){if(k.a)return {Action::Restart,{},{}};if(k.b||k.plus)return {Action::Exit,{},{}};return {};}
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
        if(k.b){screen=Screen::Library;return {};}
        if(k.x){
            draft=display_title(games[selected]);letter=0;lower_case=false;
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
    if(k.plus)return {Action::Exit,{}};
    if(k.r){update_notice.clear();return {Action::CheckUpdate,{},{}};}
    if(k.l){settings_cursor=0;screen=Screen::Settings;return {};}
    // Triggers select a specific platform. At a row edge the D-pad toggles.
    const bool edge=(k.pad_left!=k.pad_right) && !k.up && !k.down &&
        (games.empty() || (k.pad_left && selected%columns==0) ||
         (k.pad_right && (selected%columns==columns-1 || selected+1==int(games.size()))));
    if(k.zl || k.zr || edge){
        if(k.zl && k.zr)return {};
        const bool target=k.zl || (!k.zr && !switch1_tab);
        if(target==switch1_tab)return {};
        switch1_tab=target;
        std::swap(selected,other_selection);
        if(tabs_dirty)scan();
        else{
            games.swap(other_games);
            selected=std::min(selected,std::max(0,int(games.size())-1));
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
    return {};
}
void Menu::draw(Canvas& c){
    ++frames;
    c.Clear(bg);
    const bool editing=screen==Screen::Edit||screen==Screen::Move;
    text(c,32,46,"N Launcher Plus",29,white);
    text(c,395,44,"ZL",17,muted);
    text(c,470,46,"Switch 1",23,switch1_tab?white:muted);
    text(c,660,46,"Switch 2",23,switch1_tab?muted:white);
    text(c,823,44,"ZR",17,muted);
    c.FillRoundRect(switch1_tab?466:656,56,103,6,3,MakeColor(252,96,98));
    const std::time_t now=std::time(nullptr);
    if(const auto* clock_time=std::localtime(&now)){
        char buf[24]{};
        if(std::strftime(buf,sizeof buf,"%H:%M",clock_time))text(c,1170,46,buf,22,white);
    }
    text(c,32,121,switch1_tab?"Switch 1":"Switch 2",37,white);
    text(c,217,119,std::to_string(games.size())+tr(" jogos"," games"),21,muted);
    if(!editing)text(c,962,119,tr("L  Ajustes","L  Settings"),16,muted);
    if(games.empty()){
        text(c,155,260,tr("Nenhum jogo nesta aba","No games in this tab"),36);
        text(c,155,305,tr("ZL para Switch 1, ZR para Switch 2.","Press ZL for Switch 1 or ZR for Switch 2."),22,muted);
        text(c,155,344,tr("Arquivos completos e pastas com partes 00, 01… são aceitos.","Single files and split folders (00, 01…) are supported."),18,muted);
        c.FillRoundRect(155,387,260,52,12,accent);text(c,174,421,tr("−  Escolher pasta","−  Choose folder"),22,bg);
    }else{
        const int cols=editing?4:columns,count=2*cols,side=editing?196:212;
        const int page=selected/count*count;
        text(c,editing?800:1178,119,std::to_string(1+page/count)+" / "+std::to_string((games.size()+count-1)/count),16,muted);
        for(int i=page;i<std::min(page+count,int(games.size()));++i){
            const auto& g=games[i];
            const int x=(editing?32:38)+(i-page)%cols*(editing?218:248),y=143+(i-page)/cols*(editing?249:250);
            const bool focus=i==selected;
            const std::string key=g.id.empty()?g.path:g.id;
            auto [it,added]=icons.try_emplace(key);
            if(added){
                const auto custom=appearance.find("cover_"+appearance_id(g));
                const bool loaded=custom!=appearance.end()&&read_cover(custom->second,it->second);
                if(!loaded&&!g.id.empty())Images::LoadFile(Flow::OnCard(std::string(Flow::kCache)+"/"+g.id+".jpg"),it->second,256);
            }
            c.FillRoundRect(x-5,y-5,side+10,side+10,12,focus?MakeColor(54,237,243):line);
            if(!it->second.Empty())image(c,it->second,x,y,side,side,8);
            else{
                c.FillRect(x,y,side,side,panel);
                text(c,x+side/2-31,y+side/2+15,"N+",43,accent);
            }
            if(!g.error.empty()){
                c.FillRoundRect(x+6,y+6,30,30,10,MakeColor(255,171,123));
                text(c,x+18,y+28,"!",20,bg);
            }
            if(appearance.count("fav_"+appearance_id(g))){
                c.FillRoundRect(x+side-34,y+5,29,29,10,bg);
                edit_symbol(c,x+side-20,y+19,3,MakeColor(255,205,65));
            }
            text(c,x,y+27+side,fit(display_title(g),focus&&!editing?side-61:side,18),18,focus?white:muted);
            if(focus && screen==Screen::Library){
                const auto id=g.path+"|"+g.id;
                auto entry=badge_flags.try_emplace(id,0u);
                if(entry.second){
                    bool dlc=!g.dlc_paths.empty(),upd=!g.update_path.empty();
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
        for(auto it=icons.begin();icons.size()>24 && it!=icons.end();){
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
            switch1_tab?tr("Mover para Switch 2","Move to Switch 2"):tr("Mover para Switch 1","Move to Switch 1")};
        for(int i=0;i<5;++i){
            const int y=224+59*i;
            const auto ink=edit_row==i?bg:white;
            if(i==edit_row)c.FillRoundRect(918,y,330,53,12,accent);
            edit_symbol(c,946,y+26,i,ink);
            text(c,974,y+34,fit(rows[i],260,20),20,ink);
        }
        c.FillRect(930,531,305,1,line);
        if(screen==Screen::Move){
            text(c,930,570,tr("Direcional para mover","D-pad to move"),17,accent);
            text(c,930,600,std::to_string(selected+1)+" / "+std::to_string(games.size()),16,muted);
        }else text(c,930,583,tr("X  Recarregar biblioteca","X  Refresh library"),17,muted);
        text(c,930,691,screen==Screen::Move?tr("B  Cancelar     A  Salvar","B  Cancel     A  Save"):tr("B  Voltar     A  Selecionar","B  Back     A  Select"),20,white);
        return;
    }
    if(!update_notice.empty())text(c,34,662,fit(update_notice,1210,15),15,muted);
    c.FillRect(32,671,1216,1,line);
    text(c,34,704,tr("A  Jogar","A  Play"),18,accent);
    text(c,194,704,games.empty()?tr("X  Recarregar","X  Refresh"):tr("X  Editar jogo","X  Edit game"),18,white);
    text(c,430,704,tr("Y  Opções","Y  Options"),18,white);
    text(c,652,704,tr("−  Pasta","−  Folder"),18,muted);
    text(c,843,704,tr("R  Atualizações","R  Updates"),18,muted);
    text(c,1156,704,tr("+  Sair","+  Exit"),18,muted);
    if(screen!=Screen::Library){
        c.FillRect(0,0,1280,720,MakeColor(0,0,0,185));
        if(screen==Screen::Options)c.FillRoundRect(238,65,805,590,22,panel);
        else c.FillRoundRect(238,126,805,476,22,panel);
        if(screen==Screen::Settings){
            text(c,270,170,tr("Ajustes do aplicativo","App settings"),26);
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
            for(int i=0;i<5;++i){
                int y=192+i*50;
                c.FillRoundRect(265,y,750,38,9,settings_cursor==i?MakeColor(36,72,69):bg);
                text(c,283,y+26,s_labels[i],18,settings_cursor==i?accent:white);
                text(c,785,y+26,fit(s_values[i],215,16),16,accent);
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
            int y=476;for(const auto& row:WrapLines(font,s_help,16,720)){text(c,273,y,row,16,muted);y+=23;}
            text(c,273,578,tr("A / Esq / Dir  Alterar   ·   B  Voltar","A / Left / Right  Change   ·   B  Back"),18,accent);
        }else if(screen==Screen::Picker){
            text(c,270,171,tr("Onde estão seus jogos?","Where are your games?"),28);text(c,270,207,fit(picker,730,16),16,accent);
            if(dirs.empty())text(c,273,274,tr("Nenhuma subpasta. Y seleciona esta pasta.","No subfolders. Press Y to use this folder."),19,muted);
            int first=folder_cursor/6*6;
            for(int i=first;i<std::min(first+6,int(dirs.size()));++i){int y=229+(i-first)*47;c.FillRoundRect(265,y,750,42,8,i==folder_cursor?MakeColor(36,72,69):panel);text(c,282,y+28,fit(dirs[i],705,19),19,i==folder_cursor?accent:white);}
            text(c,274,574,tr("A  Abrir   ·   B  Voltar   ·   Y  Usar esta pasta","A  Open   ·   B  Back   ·   Y  Use this folder"),18,accent);
        }else if(screen==Screen::Rename){
            text(c,266,172,tr("Renomear jogo","Rename title"),26);
            text(c,782,170,tr("X  Cancelar","X  Cancel"),17,muted);
            c.FillRoundRect(265,189,750,54,10,bg);
            auto visible=draft;
            while(!visible.empty()&&font.Measure(visible,22)>688){
                std::size_t i=1;
                while(i<visible.size()&&(static_cast<unsigned char>(visible[i])&0xc0)==0x80)++i;
                visible.erase(0,i);
            }
            if(draft.empty())text(c,283,223,tr("Salvar vazio restaura o título original","Save blank to restore the original title"),18,muted);
            else text(c,283,224,(visible==draft?visible:"…"+visible)+"|",22,white);
            const auto chars=keyboard_chars(lower_case);
            for(int i=0;i<50;++i){
                const int x=266+i%10*75,y=257+i/10*48;
                c.FillRoundRect(x,y,68,41,8,i==letter?accent:bg);
                const std::string ch(1,chars[i]);
                text(c,x+(68-int(font.Measure(ch,21)))/2,y+28,ch,21,i==letter?bg:white);
            }
            text(c,270,530,tr("A  Digitar     Y  Espaço     B  Apagar     L3  Aa","A  Type     Y  Space     B  Backspace     L3  Aa"),18,white);
            text(c,270,571,tr("−  Limpar     +  Salvar","−  Clear     +  Save"),19,accent);
        }else if(screen==Screen::Cover){
            text(c,266,170,tr("Alterar capa","Change cover"),26);
            text(c,266,202,covers_dir,16,accent);
            const int first=cover_index/6*6;
            for(int i=first;i<=int(cover_files.size())&&i<first+6;++i){
                const int y=223+(i-first)*46;
                c.FillRoundRect(265,y,446,40,9,cover_index==i?MakeColor(36,72,69):bg);
                const std::string label=i?cover_files[i-1]:std::string(tr("Restaurar original","Restore original"));
                text(c,281,y+27,fit(label,410,17),17,cover_index==i?accent:white);
            }
            c.FillRoundRect(737,222,278,278,14,bg);
            if(!preview.Empty())image(c,preview,748,233,256,256);
            else text(c,757,367,cover_index?tr("Imagem inválida","Invalid image"):tr("Sem capa","No cover"),17,muted);
            text(c,270,531,tr("PNG/JPG quadrado (256 x 256). Mantenha a imagem no cartão SD.","Square PNG/JPG (256 x 256). Keep the image on your SD card."),16,muted);
            text(c,270,574,tr("A  Aplicar     X  Recarregar     B  Voltar","A  Apply     X  Refresh     B  Back"),18,accent);
        }else if(screen==Screen::Options){
            const auto& g=games[selected];
            const bool packed=g.format=="nup";
            const std::string upd=packed?std::string{}:effective_update(g);
            const auto dlcs=packed?std::vector<std::string>{}:game_dlcs(g);
            const bool dlc_off=!packed && dlc_is_off(g);
            const bool update_off=!packed && upd.empty() && update_is_disabled(g);
            std::string version=tr("Desconhecida","Unknown");
            if(g.is_switch1&&sw1_extracted(g)){
                nx2link::Sw1ExtractInfo ex;
                if(nx2link::read_extracted_sw1_info(std::filesystem::u8path(Flow::OnCard(g.Folder()+"/game")),ex)&&!ex.version.empty())
                    version=ex.version;
            }
            std::string update_text=tr("Nenhum","None");
            std::string dlc_text=std::to_string(dlcs.size())+tr(" encontrado(s)"," found");
            if(packed){
                update_text=dlc_text=tr("Não verificado","Not checked");
            }else{
                if(update_off)update_text=tr("Desativado","Disabled");
                else if(!upd.empty())update_text=upd==g.update_path&&!g.update_version.empty()
                    ?std::string("v")+g.update_version:std::string(tr("Selecionado","Selected"));
                if(dlc_off)dlc_text=tr("Desativado","Disabled");
            }
            text(c,266,106,fit(display_title(g),520,24),24,white);
            text(c,798,104,fit(g.id,216,15),15,muted);
            c.FillRoundRect(265,121,750,131,14,MakeColor(32,43,58));
            const auto field=[&](int col,int row,const std::string& label,const std::string& value){
                const int x=284+col*248,y=145+row*59;
                text(c,x,y,label,14,muted);
                text(c,x,y+25,fit(value,212,18),18,white);
            };
            field(0,0,tr("Plataforma","Platform"),g.is_switch1?"Switch 1":"Switch 2");
            std::string format=g.format;
            for(char& ch:format)ch=static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            field(1,0,tr("Formato","Format"),format);
            field(2,0,tr("Tamanho do arquivo","File size"),g.size?Flow::HumanSize(g.size):tr("Desconhecido","Unknown"));
            field(0,1,tr("Versão extraída","Extracted version"),version);
            field(1,1,tr("Atualização","Update"),update_text);
            field(2,1,"DLC",dlc_text);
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
                        :tr("Update: Embutido no NUP","Update: Bundled in NUP"))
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
                row_str[8]=g.format=="nup"?std::string(tr("DLC: Não disponível para NUP","DLC: Not available for NUP"))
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
            for(int i=0;i<nrows;++i){int y=rtop+i*rstep;c.FillRoundRect(265,y,750,rh,9,cursor==i?MakeColor(36,72,69):bg);text(c,284,y+rty,fit(row_str[i],710,rfs),rfs,cursor==i?accent:white);}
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
                c.FillRoundRect(265,y,750,41,8,i==mods_cursor?MakeColor(36,72,69):bg);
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
                c.FillRoundRect(265,y,750,42,8,i==upd_cursor?MakeColor(36,72,69):bg);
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
                c.FillRoundRect(265,y,750,40,8,i==donor_cursor?MakeColor(36,72,69):bg);
                text(c,284,y+27,fit(label,705,19),19,i==donor_cursor?accent:white);
            }
            text(c,273,574,tr("A  Selecionar doador   ·   B  Voltar","A  Select donor   ·   B  Back"),18,accent);
        }else if(screen==Screen::Memory){
            text(c,270,175,tr("Memória por jogo","Per-game memory"),28);text(c,270,210,fit(games[selected].title,730,18),18,muted);
            const char* labels[]={tr("Memória do jogo","Game memory"),tr("Reserva do carregador","Loader reservation")};
            for(int i=0;i<2;++i){int y=242+i*73;auto value=i==0?memory.game_mb:memory.loader_mb;std::string shown=value?std::to_string(value)+" MiB":tr("Automático","Automatic");
                c.FillRoundRect(265,y,750,61,10,memory_cursor==i?MakeColor(36,72,69):bg);text(c,284,y+39,labels[i],22,memory_cursor==i?accent:white);text(c,782,y+39,shown,20,accent);}
            std::string help=memory_cursor==0
                ?tr("Limite informado ao jogo na abertura. Valores altos demais podem impedir o início. Automático mantém o padrão.","Memory limit reported to the game at launch. Values too high may prevent startup. Automatic keeps the default.")
                :tr("Reserva inicial para módulos e leituras. Reservar demais reduz o espaço disponível ao jogo. Automático inicia com 1536 MiB e devolve o excedente.","Initial reservation for modules and reads. Reserving too much reduces space available to the game. Automatic starts with 1536 MiB and returns unused memory.");
            int y=433;for(const auto& line:WrapLines(font,help,18,720)){text(c,273,y,line,18,muted);y+=28;}
            text(c,273,574,tr("Esq/Dir  Ajustar  ·  A  Salvar  ·  X  Auto  ·  B  Cancelar","Left/Right  Adjust  ·  A  Save  ·  X  Auto  ·  B  Cancel"),16,accent);
        }else if(screen==Screen::Update){
            text(c,270,179,tr("Atualizar N Launcher","Update N Launcher"),28);text(c,273,238,std::string(tr("Versão atual: ","Current version: "))+NX2LINK_VERSION,22,muted);text(c,273,278,std::string(tr("Nova versão: ","New version: "))+update_version,24,accent);text(c,273,320,"Download: "+Flow::HumanSize(update_size),20,muted);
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
