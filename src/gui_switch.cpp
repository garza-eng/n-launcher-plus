// SPDX-License-Identifier: GPL-2.0-or-later
#include <switch.h>
#include "gui.hpp"
#include "nx2link/update.hpp"
#include "nx2link/http.hpp"
#include "nx2link/layout.hpp"
#include "nx2link/version.hpp"
#include "launch_trace.hpp"
#include "nx2link/frame_acquire.hpp"
extern "C" { struct CpuWindow; CpuWindow* cpuwinGet(NWindow*); Result cpuwinWaitImage(CpuWindow*,u32); }
#include "nx2link/input.hpp"
#include "nx2link/program.hpp"
#include "nx2link/loader_probe.hpp"
#include "nx2link/cache.hpp"
#include "nx2link/crypto.hpp"
#include "nx2link/sw1_container.hpp"
#include "lfs/lfs_run.h"
#include "lfs/standin_nso.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <cstring>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <cmath>
#include <new>
#if __has_include(<switch/services/audout.h>)
#include <switch/services/audout.h>
#endif
#include "plus_audio.inc"
#include "plus_zoom.inc"
extern "C" const unsigned char nl_runtime_begin[],nl_runtime_end[];
namespace {
void remove_tree_horizon(const std::filesystem::path& p){
    namespace fs=std::filesystem;
    std::error_code ec;
    if(!fs::exists(p,ec)||ec)return;
    if(fs::is_directory(p,ec)&&!ec){
        std::vector<fs::path> kids;
        {
            for(auto it=fs::directory_iterator(p,ec);!ec&&it!=fs::directory_iterator();it.increment(ec))
                kids.push_back(it->path());
        }
        for(const auto& k:kids)remove_tree_horizon(k);
    }
    fs::remove(p,ec);
}
bool copy_tree_horizon(const std::filesystem::path& src,const std::filesystem::path& dst){
    namespace fs=std::filesystem;
    std::error_code ec;
    if(!fs::is_directory(src,ec)||ec)return false;
    fs::create_directories(dst,ec);
    if(ec)return false;
    std::vector<std::pair<fs::path,bool>> kids;
    {
        for(auto it=fs::directory_iterator(src,ec);!ec&&it!=fs::directory_iterator();it.increment(ec)){
            std::error_code tec;
            kids.push_back({it->path(),it->is_directory(tec)&&!tec});
        }
    }
    if(ec)return false;
    std::vector<char> buf(65536);
    for(const auto& [kp,is_dir]:kids){
        const fs::path out_p=dst/kp.filename();
        if(is_dir){
            if(!copy_tree_horizon(kp,out_p))return false;
        }else{
            FILE* in=std::fopen(kp.string().c_str(),"rb");
            if(!in)return false;
            FILE* out=std::fopen(out_p.string().c_str(),"wb");
            if(!out){std::fclose(in);return false;}
            bool ok=true;
            for(;;){
                const size_t n=std::fread(buf.data(),1,buf.size(),in);
                if(n>0&&std::fwrite(buf.data(),1,n,out)!=n){ok=false;break;}
                if(n<buf.size()){if(std::ferror(in))ok=false;break;}
            }
            if(std::fclose(out)!=0)ok=false;
            std::fclose(in);
            if(!ok)return false;
        }
    }
    return true;
}
void install_runtime(){
    nlauncher::launch_trace("runtime.install.begin");
    namespace fs=std::filesystem;
    fs::create_directories("sdmc:/switch/n-launcher/.runtime");
    nlauncher::launch_trace("runtime.directory.ready");
    const fs::path final="sdmc:/switch/n-launcher/.runtime/n-launcher-game.nro",temp="sdmc:/switch/n-launcher/.runtime/n-launcher-game.nro.tmp",old="sdmc:/switch/n-launcher/.runtime/n-launcher-game.nro.previous";
    auto size=static_cast<size_t>(reinterpret_cast<uintptr_t>(nl_runtime_end)-reinterpret_cast<uintptr_t>(nl_runtime_begin));
    nlauncher::launch_trace("runtime.embedded.ready",std::to_string(size));
    {std::error_code ec;if(fs::file_size(final,ec)==size&&!ec){std::ifstream in(final,std::ios::binary);std::vector<uint8_t> existing(size);in.read(reinterpret_cast<char*>(existing.data()),std::streamsize(size));if(in&&nx2link::digest256(existing.data(),existing.size())==nx2link::digest256(nl_runtime_begin,size))return;}}
    {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(nl_runtime_begin),std::streamsize(size));out.close();if(!out)throw std::runtime_error("Não foi possível gravar o carregador no SD");}
    nlauncher::launch_trace("runtime.file.written");
    bool previous=fs::exists(final);
    if(previous){fs::remove(old);fs::rename(final,old);}
    try{fs::rename(temp,final);}catch(...){if(previous)fs::rename(old,final);throw;}
    if(previous)fs::remove(old);
    nlauncher::launch_trace("runtime.install.ready");
}
struct Job {
    Thread thread{};std::mutex lock;std::atomic<bool> done{},cancel{};
    nlauncher::Request request;std::string message,result;bool success{},automatic{},english{},beta{};std::atomic<float> fraction{-1};
    nx2link::UpdateManifest manifest;std::filesystem::path executable;bool newer{};
    nx2link::Sw1ExtractInfo sw1_info{};std::string sw1_home,sw1_data,sw1_saves,sw1_name,sw1_aoc;
    void status(std::string s){std::lock_guard<std::mutex> guard(lock);message=std::move(s);}
    const char* tr(const char* pt,const char* en)const{return english?en:pt;}
};
// The game's DLC packages extracted into <its folder>/aoc: each one's data as a folder of parts, served to the game from the
// card by the service stand-in; nothing is installed on the console. Of several packages of one DLC, the newest (its content
// meta's version; when equal, the one already extracted). One that can't be used (another game's, compressed, unreadable) is
// left out and named in the note returned; the game still starts.
std::string extract_dlcs(Job& job,const nx2link::KeySet& keys,const std::string& tid,const std::vector<std::string>& dlcs){
    const uint64_t app=std::strtoull(tid.c_str(),nullptr,16);
    job.sw1_aoc=job.sw1_data+"/aoc";
    const auto name_of=[](const std::string& p){const auto at=p.find_last_of('/');return at==std::string::npos?p:p.substr(at+1);};
    const auto canceled=[&]{
        if(job.cancel.load())throw std::runtime_error(job.tr("Extração cancelada. O arquivo original foi preservado.","Extraction canceled. The original file was preserved."));
    };
    const auto extracted_nca=[&](uint32_t index){
        char name[8];std::snprintf(name,sizeof name,"%04x",unsigned(index));
        std::ifstream ok(std::filesystem::u8path(job.sw1_aoc+"/"+name+"/.ok"),std::ios::binary);
        std::string line;std::getline(ok,line);
        return line.rfind("nca=",0)==0?line.substr(4):std::string{};
    };
    struct Pick{std::string path;nx2link::AocIdentity id;};
    std::map<uint32_t,Pick> chosen;
    std::string notes;
    for(const auto& dlc:dlcs){
        canceled();
        job.status(std::string(job.tr("Lendo DLC","Reading DLC"))+" ("+name_of(dlc)+")");
        nx2link::AocIdentity id;std::string err;
        try{
            const nx2link::Input in{std::filesystem::u8path(Flow::OnCard(dlc))};
            if(!nx2link::read_aoc_identity(in,keys,app,id,err)){notes+="\nDLC "+name_of(dlc)+": "+err;continue;}
        }catch(const std::exception& e){notes+="\nDLC "+name_of(dlc)+": "+e.what();continue;}
        const auto it=chosen.find(id.index);
        if(it==chosen.end()){chosen.emplace(id.index,Pick{dlc,id});continue;}
        const bool newer=id.version>it->second.id.version||
                         (id.version==it->second.id.version&&id.nca!=it->second.id.nca&&extracted_nca(id.index)==id.nca);
        if(newer)it->second=Pick{dlc,id};
    }
    for(const auto& [index,pick]:chosen){
        canceled();
        const std::string dname=name_of(pick.path);
        uint32_t got=0;std::string derr;
        const nx2link::Input din{std::filesystem::u8path(Flow::OnCard(pick.path))};
        if(!nx2link::extract_aoc_for_layered(din,keys,std::filesystem::u8path(job.sw1_aoc),app,got,
            [&](const std::string& step,double frac){canceled();job.status(step+" ("+dname+")");job.fraction.store(float(frac));},derr))
            notes+="\nDLC "+dname+": "+derr;
    }
    return notes.empty()?notes:std::string(job.tr("\n\nDLC deixado de fora:","\n\nDLC left out:"))+notes;
}
void work(void* arg){
    auto& job=*static_cast<Job*>(arg);
    FILE* log=nullptr;
    try{
        const bool launching=job.request.action==nlauncher::Action::Launch;
        if(launching)nlauncher::launch_trace("worker.started");
        std::filesystem::create_directories("sdmc:/switch/n-launcher/logs");
        const bool updating=job.request.action==nlauncher::Action::CheckUpdate||job.request.action==nlauncher::Action::InstallUpdate;
        log=std::fopen(updating?"sdmc:/switch/n-launcher/logs/update-operation.log":"sdmc:/switch/n-launcher/logs/menu-operation.log","wb");
        auto fetch=[&](const std::string& url,const nx2link::UpdateSink& sink,uint64_t limit){nx2link::fetch_update_https(url,[&](const uint8_t* bytes,size_t n){if(job.cancel.load())throw std::runtime_error(job.tr("Atualização cancelada; aplicativo atual preservado","Update canceled; current application preserved"));sink(bytes,n);},limit);};
        if(job.request.action==nlauncher::Action::CheckUpdate){
            const auto channel=job.beta?nx2link::UpdateChannel::Beta:nx2link::UpdateChannel::Stable;
            job.status(job.beta?job.tr("Consultando build de testes (Beta) no GitHub…","Checking test build (Beta) on GitHub…"):job.tr("Consultando a versão pública no GitHub…","Checking public release on GitHub…"));
            job.manifest=nx2link::check_update(fetch,channel);
            job.newer=nx2link::update_available(job.manifest,NX2LINK_VERSION,job.executable,channel);
            job.result=std::string(job.beta?job.tr("Você já usa o build beta mais recente: ","You are already on the latest beta build: "):job.tr("Você já usa a versão mais recente: ","You are already on the latest version: "))+NX2LINK_VERSION;
        }else if(job.request.action==nlauncher::Action::InstallUpdate){
            const auto channel=job.beta?nx2link::UpdateChannel::Beta:nx2link::UpdateChannel::Stable;
            nx2link::install_update(job.manifest,NX2LINK_VERSION,job.executable,fetch,[&](const std::string& step,double fraction){if(job.cancel.load())throw std::runtime_error(job.tr("Atualização cancelada; aplicativo atual preservado","Update canceled; current application preserved"));job.status(step);job.fraction.store(float(fraction));},channel);job.result=job.tr("Atualização verificada e instalada. Reabra o aplicativo.","Update verified and installed. Reopen the application.");
        }else if(job.request.action==nlauncher::Action::Probe){job.status(job.tr("Testando o carregador da sessão ativa…","Testing the active session loader…"));job.result=nx2link::run_loader_probe();}
        else if(job.request.action==nlauncher::Action::LaunchSw1||
                (job.request.action==nlauncher::Action::Prepare&&(job.request.path.empty()||
                 nx2link::detect_container_kind(job.request.path)!=nx2link::ContainerKind::Nup||
                 (job.request.id.size()>=2&&job.request.id[0]=='0'&&job.request.id[1]=='1')||
                 (!job.request.id.empty()&&Flow::ReadSettings(std::string(Flow::kHome)+"/"+job.request.id+"/game.cfg")["force_lfs"]=="1")))){
            if(lfs_in_place()){
                char rmsg[384]{};
                lfs_put_back(rmsg,sizeof rmsg);
            }
            const bool launch_after=job.request.action==nlauncher::Action::LaunchSw1;
            if(launch_after){
                job.status(job.tr("Verificando LayeredFS do kaiHEN…","Checking kaiHEN LayeredFS…"));
                LfsSupport lfs{};lfs_support(&lfs);
                if(!lfs.usable)throw std::runtime_error(lfs.why[0]?lfs.why:job.tr("kaiHEN LayeredFS indisponível (atualize para 20261128.1+)","kaiHEN LayeredFS unavailable (update to 20261128.1+)"));
            }
            std::string tid=job.request.id;
            std::string dlc_notes;
            if(job.request.path.empty()){
                if(tid.empty())throw std::runtime_error(job.tr("Title ID indisponível para jogo extraído","Title ID unavailable for extracted game"));
                job.sw1_data="sdmc:/switch/n-launcher/"+tid;
                job.sw1_home=job.sw1_data+"/game";
                job.sw1_saves=job.sw1_data+"/lfs-save";
                job.sw1_name=job.request.title.empty()?tid:job.request.title;
                if(!nx2link::read_extracted_sw1_info(std::filesystem::u8path(job.sw1_home),job.sw1_info))
                    throw std::runtime_error(job.tr("Pasta extraída do jogo não encontrada ou incompleta.","Extracted game folder missing or incomplete."));
                if(!job.request.dlc_off&&!job.request.dlc_paths.empty()){  // (its DLC packages still on the card)
                    nx2link::KeySet keys;std::string kpath,kerr;
                    if(!nx2link::load_default_prod_keys("sdmc:",keys,kpath,kerr))throw std::runtime_error(kerr);
                    dlc_notes=extract_dlcs(job,keys,tid,job.request.dlc_paths);
                }
            }else if(nx2link::detect_container_kind(job.request.path)==nx2link::ContainerKind::Nup){
                nx2link::Input input{std::filesystem::u8path(Flow::OnCard(job.request.path))};
                if(tid.empty()){
                    auto inv=nx2link::inspect(input);
                    uint64_t btid=0;
                    for(const auto& p:inv.packages)if(p.kind<=1){btid=p.title;if(p.kind==0)break;}
                    if(!btid)throw std::runtime_error(job.tr("Title ID indisponível no NUP","Title ID unavailable in NUP"));
                    char hex[20];std::snprintf(hex,sizeof hex,"%016llx",static_cast<unsigned long long>(btid));tid=hex;
                }
                job.sw1_data="sdmc:/switch/n-launcher/"+tid;
                job.sw1_home=job.sw1_data+"/game";
                job.sw1_saves=job.sw1_data+"/lfs-save";
                job.sw1_name=job.request.title.empty()?tid:job.request.title;
                std::string eerr;
                if(!nx2link::extract_nup_for_layered(input,std::filesystem::u8path(job.sw1_home),job.sw1_info,
                    [&](const std::string& step,double frac){
                        if(job.cancel.load())throw std::runtime_error(job.tr("Extração cancelada. O arquivo original foi preservado.","Extraction canceled. The original file was preserved."));
                        job.status(step);job.fraction.store(float(frac));
                    },eerr,!launch_after))throw std::runtime_error(eerr);
            }else{
                nx2link::KeySet keys;std::string kpath,kerr;
                if(!nx2link::load_default_prod_keys("sdmc:",keys,kpath,kerr))throw std::runtime_error(kerr);
                nx2link::Input input{std::filesystem::u8path(Flow::OnCard(job.request.path))};
                if(tid.empty()){
                    nx2link::Sw1Metadata meta;std::string merr;
                    if(!nx2link::read_sw1_metadata(input,keys,meta,merr)||meta.base_title_id==0)throw std::runtime_error(merr.empty()?"Title ID indisponível":merr);
                    char hex[20];std::snprintf(hex,sizeof hex,"%016llx",static_cast<unsigned long long>(meta.base_title_id));tid=hex;
                }
                job.sw1_data="sdmc:/switch/n-launcher/"+tid;
                job.sw1_home=job.sw1_data+"/game";
                job.sw1_saves=job.sw1_data+"/lfs-save";
                job.sw1_name=job.request.title.empty()?tid:job.request.title;
                std::unique_ptr<nx2link::Input> upd_in;
                std::vector<std::string> dlcs=job.request.dlc_paths;
                if(!job.request.update_path.empty()){
                    auto in=std::make_unique<nx2link::Input>(std::filesystem::u8path(Flow::OnCard(job.request.update_path)));
                    nx2link::Sw1Metadata um;std::string ue;
                    // (a DLC chosen as the update, as before the picker told them apart: extracted as DLC)
                    if(nx2link::read_sw1_metadata(*in,keys,um,ue)&&um.is_dlc){
                        if(std::find(dlcs.begin(),dlcs.end(),job.request.update_path)==dlcs.end())dlcs.push_back(job.request.update_path);
                    }else upd_in=std::move(in);
                }
                std::string eerr;
                if(!nx2link::extract_sw1_for_layered(input,keys,std::filesystem::u8path(job.sw1_home),job.sw1_info,
                    [&](const std::string& step,double frac){
                        if(job.cancel.load())throw std::runtime_error(job.tr("Extração cancelada. O arquivo original foi preservado.","Extraction canceled. The original file was preserved."));
                        job.status(step);job.fraction.store(float(frac));
                    },eerr,upd_in.get(),!launch_after))throw std::runtime_error(eerr);
                if(!job.request.dlc_off)dlc_notes=extract_dlcs(job,keys,tid,dlcs);
            }
            job.result=std::string(launch_after
                ?job.tr("Jogo pronto para iniciar via LayeredFS.","Game ready to launch via LayeredFS.")
                :job.tr("Jogo extraído e pronto! Você já pode iniciar ou excluir o arquivo original em Y → Opções.","Game extracted and ready! You can now play or delete the original file in Y → Options."))+dlc_notes;
        }
        else{
            nx2link::Input input{std::filesystem::u8path(Flow::OnCard(job.request.path))};
            if(job.request.action==nlauncher::Action::Prepare||job.request.action==nlauncher::Action::Launch){
                if(launching)nlauncher::launch_trace("program.begin");
                auto n=nx2link::prepare_program(input,[&](const std::string& line){
                    if(log){std::fprintf(log,"%s\n",line.c_str());std::fflush(log);}
                    if(launching)nlauncher::launch_trace("program.step",line);
                    if(job.cancel.load())throw std::runtime_error(job.tr("Operação cancelada. O NUP original foi preservado.","Operation canceled. The original NUP was preserved."));
                    job.status(line);
                });
                if(launching)nlauncher::launch_trace("program.ready");
                if(launching)nlauncher::launch_trace("cache.begin");
                auto cached=nx2link::prepare_cache(input,"sdmc:/switch/n-launcher/content",[&](const std::string& message,double value){
                    if(job.cancel.load())throw std::runtime_error(job.tr("Preparação cancelada. O NUP original foi preservado.","Preparation canceled. The original NUP was preserved."));
                    job.status(message);job.fraction.store(float(value));
                });
                if(launching)nlauncher::launch_trace("cache.ready",std::to_string(cached));
                if(job.cancel.load())throw std::runtime_error(job.tr("Preparação cancelada antes de iniciar o jogo. Cache verificado preservado.","Preparation canceled before launching the game. Verified cache preserved."));
                if(job.request.action==nlauncher::Action::Launch)install_runtime();
                job.result=std::string(job.tr("Programa preparado: ","Program prepared: "))+std::to_string(n)+job.tr(" módulos.\nCache: "," modules.\nCache: ")+std::to_string(cached)+job.tr(" arquivos grandes verificados."," large files verified.");
            }else{auto info=nx2link::inspect(input);job.result=std::string(job.tr("Índice SHA-256 válido.\n","Valid SHA-256 index.\n"))+std::to_string(input.parts().size())+job.tr(" partes · "," parts · ")+std::to_string(info.packages.size())+job.tr(" pacotes · "," packages · ")+std::to_string(info.files)+job.tr(" arquivos.\nO conteúdo de cada arquivo ainda não foi verificado."," files.\nIndividual file contents have not been verified yet.");}
        }
        job.success=true;
    }catch(const std::exception& e){job.result=e.what();if(job.request.action==nlauncher::Action::Launch)nlauncher::launch_trace("worker.error",job.result);}
    if(log){std::fprintf(log,"%s\n",job.result.c_str());std::fclose(log);}
    if(job.request.action==nlauncher::Action::Launch)nlauncher::launch_trace("worker.finished",job.success?"success":"failed");
    job.done.store(true);
}
struct FrameStats {
    using Clock=std::chrono::steady_clock;
    Clock::time_point start{},last{},draw_start{},draw_end{};
    unsigned count{},missed{};
    long long max_gap{},max_draw{},max_present{};
    static long long us(Clock::time_point a,Clock::time_point b){
        return std::chrono::duration_cast<std::chrono::microseconds>(b-a).count();
    }
    void reset(){*this=FrameStats{};start=last=Clock::now();}
    void presented(){
        const auto now=Clock::now();
        ++count;
        max_gap=std::max(max_gap,us(last,now));
        max_draw=std::max(max_draw,us(draw_start,draw_end));
        max_present=std::max(max_present,us(draw_end,now));
        last=now;
    }
    void print(FILE* f,const char* phase)const{
        std::fprintf(f,"%s frames=%u timeouts=%u duration_us=%lld max_gap_us=%lld max_draw_us=%lld max_present_us=%lld\n",
            phase,count,missed,us(start,last),max_gap,max_draw,max_present);
    }
};
bool present(Framebuffer& fb,SwitchFrontend::Ui::Canvas& c,FrameStats* stats=nullptr){
    u32 pitch=0;void* pixels=nullptr;
    const Result rc=nx2link::acquire_cpu_frame(fb,pitch,pixels,[&](u32 slot)->Result {
        auto* window=cpuwinGet(fb.win);
        return window?cpuwinWaitImage(window,slot):MAKERESULT(Module_Libnx,LibnxError_NotInitialized);
    });
    if(R_FAILED(rc)){
        static unsigned said=0;
        if(stats)++stats->missed;
        else if(said++<8)nlauncher::launch_trace("display.acquire.failed",std::to_string(rc));
        // Keep the pending image untouched. The event/job loop gets control again,
        // so preparation, cancellation and handoff can progress despite a late frame.
        return rc==KERNELRESULT(TimedOut);
    }
    auto* out=static_cast<u8*>(pixels);
    for(int y=0;y<c.Height();++y)std::memcpy(out+y*pitch,c.Data()+y*c.Width(),c.Width()*4);
    framebufferEnd(&fb);
    if(stats)stats->presented();
    return true;
}
}
int main(int argc,char** argv){
    using namespace nlauncher;
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);PadState pad;padInitializeDefault(&pad);
    Framebuffer fb{};if(R_FAILED(framebufferCreate(&fb,nwindowGetDefault(),1280,720,PIXEL_FORMAT_RGBA_8888,2)))return 1;framebufferMakeLinear(&fb);
    Flow::SetCardRoot("sdmc:");auto canvas=std::make_unique<SwitchFrontend::Ui::Canvas>();Menu menu;std::unique_ptr<Job> job;
    std::string menu_path=argc>0&&argv&&argv[0]?argv[0]:Flow::OnCard(Flow::kMenuNro);
    bool startup_error=false;
    try{
        auto migration=nx2link::migrate_layout("sdmc:/",menu_path);menu_path=migration.executable;
        nx2link::confirm_update(std::filesystem::u8path(menu_path),NX2LINK_VERSION);
        if(lfs_in_place()){char rmsg[512]{};lfs_put_back(rmsg,sizeof rmsg);}
        menu.read_storage=[]()->Menu::Storage{
            auto* sd=fsdevGetDeviceFileSystem("sdmc");
            s64 available=0,total=0;
            if(!sd || R_FAILED(fsFsGetFreeSpace(sd,"/",&available)) ||
               R_FAILED(fsFsGetTotalSpace(sd,"/",&total)) ||
               total<=0 || available<0 || available>total)return {};
            return {static_cast<std::uint64_t>(available),static_cast<std::uint64_t>(total)};
        };
        menu.animate_before_launch=true;
        menu.start();
        menu.play=plus_audio::play;
        menu.audio_ready=plus_audio::open();
        menu.custom_ready=plus_audio::load_startup("sdmc:/switch/n-launcher/startup.wav");
        menu.begin_intro(*canvas);
        menu.startup_chime();
    }
    catch(const std::exception& e){startup_error=true;menu.report("Dados preservados",std::string(e.what())+". Feche o aplicativo para organizar as pastas.");}
    nx2link::UpdateManifest pending_update;
    FrameStats intro_stats,loading_stats;
    FrameStats zoom_stats;
    auto zoom_to_black=[&](){
        // The worker is finished. Keep this phase bounded if presentation stalls.
        plus_audio::close();
        std::unique_ptr<u32[]> snapshot(new(std::nothrow) u32[896*512]);
        if(!snapshot)return;
        menu.draw_launch_clean(*canvas);
        for(int y=0;y<512;++y)
            std::copy_n(canvas->Data()+(y+73)*1280+192,896,snapshot.get()+896*y);
        using Clock=std::chrono::steady_clock;
        const auto started=Clock::now();
        auto& stats=zoom_stats;stats.reset();
        for(;;){
            stats.draw_start=Clock::now();
            float t=std::chrono::duration<float>(stats.draw_start-started).count()/.35f;
            zoom_frame(*canvas,snapshot.get(),t);
            stats.draw_end=Clock::now();
            if(!present(fb,*canvas,&stats)||t>=1.f)break;
        }
    };
    bool leave=false;
    bool intro_pending=menu.intro_active_now();
    while(appletMainLoop()){
        plus_audio::pump();
        menu.audio_ready=plus_audio::available();
        padUpdate(&pad);auto bits=padGetButtonsDown(&pad);Keys k;
        k.a=bits&HidNpadButton_A;k.b=bits&HidNpadButton_B;k.x=bits&HidNpadButton_X;k.y=bits&HidNpadButton_Y;k.plus=bits&HidNpadButton_Plus;k.minus=bits&HidNpadButton_Minus;
        k.r=bits&HidNpadButton_R;k.l=bits&HidNpadButton_L;k.zr=bits&HidNpadButton_ZR;k.zl=bits&HidNpadButton_ZL;
        k.r3=(bits&HidNpadButton_StickR)!=0;
        k.l3=(bits&HidNpadButton_StickL)!=0;
        if(startup_error){if(k.b||k.plus)break;menu.draw(*canvas);if(!present(fb,*canvas))break;continue;}
        if(menu.draw_intro(*canvas,bits!=0)){
            if(!present(fb,*canvas))break;
            continue;
        }
        // Consume the skip press so it cannot launch the selected title.
        if(intro_pending&&bits)k=Keys{};
        if(intro_pending)bits=0;
        intro_pending=false;
        k.pad_left=bits&HidNpadButton_Left;
        k.pad_right=bits&HidNpadButton_Right;
        k.up=bits&HidNpadButton_AnyUp;k.down=bits&HidNpadButton_AnyDown;k.left=bits&HidNpadButton_AnyLeft;k.right=bits&HidNpadButton_AnyRight;
        bool completed_job=false;
        if(job){
            if(k.b)job->cancel.store(true);
            if(job->done.load()){
                threadWaitForExit(&job->thread);threadClose(&job->thread);
                if(job->request.action==Action::Launch || job->request.action==Action::LaunchSw1){
                    zoom_stats={};
                    if(job->success&&!job->cancel.load())zoom_to_black();
                    // One summary after preparation. Never write to the SD on each frame.
                    if(auto* f=std::fopen("sdmc:/switch/n-launcher/logs/animation.log","w")){
                        intro_stats.print(f,"opening");
                        loading_stats.print(f,"loading");
                        if(zoom_stats.count)zoom_stats.print(f,"zoom");
                        std::fclose(f);
                    }
                }
                if(job->success&&job->cancel.load()&&job->request.action==Action::Launch){job->success=false;job->result=menu.tr("Preparação cancelada antes de iniciar o jogo. Cache verificado preservado.","Preparation canceled before launching the game. Verified cache preserved.");}
                if(job->success&&job->request.action==Action::Launch){
                    const auto loader=Flow::OnCard(Flow::kGameNro);
                    const std::string args=nx2link::launch_arguments(loader,Flow::OnCard(job->request.path),menu_path,job->request.memory.loader_mb,menu.game_language_code());
                    launch_trace("handoff.begin",loader);
                    const auto next_rc=envSetNextLoad(loader.c_str(),args.c_str());
                    launch_trace("handoff.result",std::to_string(next_rc));
                    if(R_SUCCEEDED(next_rc)){menu.remember_play();leave=true;}
                    else{job->success=false;job->result=menu.tr("O hbmenu não aceitou iniciar o carregador. Consulte os registros.","hbmenu refused to start the loader. Check the logs.");}
                }
                if(job->success&&job->request.action==Action::LaunchSw1){
                    lfs_ensure_standin_nso();
                    lfs_set_allow_exploit_manual(menu.allow_exploit_manual()?1:0);
                    LfsGame lg{};
                    lg.home=job->sw1_home.c_str();
                    lg.data=job->sw1_data.c_str();
                    lg.saves=job->sw1_saves.c_str();
                    job->sw1_aoc=job->sw1_data+"/aoc";  // (the game's DLC on the card, if any: lfs_run looks)
                    lg.aoc=job->sw1_aoc.c_str();
                    lg.aoc_off=job->request.dlc_off?1:0;
                    lg.mods=nullptr;
                    lg.name=job->sw1_name.c_str();
                    lg.title=job->sw1_info.title_id;
                    lg.kind=job->sw1_info.kind;
                    lg.aspace=job->sw1_info.aspace;
                    lg.save=job->sw1_info.save_size;
                    lg.journal=job->sw1_info.journal_size;
                    lg.mode=0;lg.chosen=0;lg.self=0;lg.warned=1;lg.bits_ok=1;
                    lg.whole=1;lg.self_saves=nullptr;lg.card_save=0;lg.ngc=0;lg.standin=1;lg.sdsaves=1;lg.svc_ok=1;
                    std::string sw1_mods_base=job->sw1_data+"/mods";
                    std::string sw1_mods_arg;
                    bool mods_on=true;
                    std::string mods_enabled;
                    bool has_mods_enabled=false;
                    if(!job->request.id.empty()){
                        auto dcfg=Flow::ReadSettings(std::string(Flow::kHome)+"/"+job->request.id+"/game.cfg");
                        if(dcfg["donor_mode"]=="chosen"&&!dcfg["donor_id"].empty()){
                            lg.mode=3;
                            lg.chosen=std::strtoull(dcfg["donor_id"].c_str(),nullptr,16);
                        }
                        if(dcfg["standin"]=="0"){lg.standin=0;lg.sdsaves=0;}
                        else if(dcfg["sd_saves"]=="0")lg.sdsaves=0;
                        if(dcfg["mods"]=="0")mods_on=false;
                        if(dcfg.find("mods_enabled")!=dcfg.end()){
                            has_mods_enabled=true;
                            mods_enabled=dcfg["mods_enabled"];
                        }
                        if(!dcfg["gpu_mb"].empty()){
                            const unsigned long gm=std::strtoul(dcfg["gpu_mb"].c_str(),nullptr,10);
                            if(gm>=32&&gm<=512)lg.gpu_mb=static_cast<unsigned>(gm);
                        }
                    }
                    {
                        std::error_code mec;
                        if(has_mods_enabled){
                            if(mods_enabled!="NONE"&&!mods_enabled.empty()){
                                std::size_t pos=0;int added=0;
                                while(pos<=mods_enabled.size()&&added<8){
                                    const std::size_t bar=mods_enabled.find('|',pos);
                                    const std::string tok=mods_enabled.substr(pos,bar==std::string::npos?std::string::npos:bar-pos);
                                    if(!tok.empty()){
                                        const std::string dir=(tok==".")?sw1_mods_base:(sw1_mods_base+"/"+tok);
                                        if(std::filesystem::is_directory(std::filesystem::u8path(dir),mec)&&!mec){
                                            if(!sw1_mods_arg.empty())sw1_mods_arg+='\n';
                                            sw1_mods_arg+=dir;
                                            ++added;
                                        }
                                    }
                                    if(bar==std::string::npos)break;
                                    pos=bar+1;
                                }
                                if(!sw1_mods_arg.empty())lg.mods=sw1_mods_arg.c_str();
                            }
                        }else if(mods_on&&std::filesystem::is_directory(std::filesystem::u8path(sw1_mods_base),mec)&&!mec){
                            lg.mods=sw1_mods_base.c_str();
                        }
                    }
                    if(lg.sdsaves&&!job->sw1_saves.empty()){
                        std::error_code bec;
                        const auto src_p=std::filesystem::u8path(job->sw1_saves);
                        bool has_files=false;
                        if(std::filesystem::is_directory(src_p,bec)&&!bec){
                            has_files=(std::filesystem::directory_iterator(src_p,bec)!=std::filesystem::directory_iterator());
                        }
                        if(has_files){
                            const auto tmp_p=std::filesystem::u8path(job->sw1_saves+".bak.tmp");
                            const auto bak_p=std::filesystem::u8path(job->sw1_saves+".bak");
                            remove_tree_horizon(tmp_p);
                            if(copy_tree_horizon(src_p,tmp_p)){
                                remove_tree_horizon(bak_p);
                                std::filesystem::rename(tmp_p,bak_p,bec);
                            }else{
                                remove_tree_horizon(tmp_p);
                            }
                        }
                    }
                    char lmsg[512]{};
                    menu.remember_play();
                    const int lrc=lfs_launch(&lg,lmsg,sizeof lmsg);
                    if(lrc==0){framebufferClose(&fb);svcExitProcess();}
                    job->success=false;
                    menu.remember_play(true);
                    job->result=lmsg[0]?std::string(lmsg):std::string(menu.tr("Não foi possível iniciar via LayeredFS.","Could not launch via LayeredFS."));
                }
                if(job->success&&job->request.action==Action::CheckUpdate&&job->cancel.load()){job->success=false;job->result=menu.tr("Verificação cancelada.","Check canceled.");}
                if(job->success&&job->request.action==Action::CheckUpdate&&job->newer){pending_update=job->manifest;menu.offer_update(job->beta?(pending_update.version+" (Beta)"):pending_update.version,pending_update.size);}
                else if(job->success&&job->request.action==Action::InstallUpdate)menu.offer_restart();
                else if(job->automatic)menu.finish_auto_check(!job->success,job->cancel.load());
                else menu.finish_job(job->success?menu.tr("Operação concluída","Operation complete"):menu.tr("Operação interrompida","Operation interrupted"),job->result+menu.tr("\nRegistro: /switch/n-launcher/logs/","\nLog: /switch/n-launcher/logs/"));
                if(!job->success&&!job->cancel.load()&&!job->automatic)menu.signal_error();
                job.reset();completed_job=true;
            }else if(menu.showing_launch()){
                menu.launch_progress(job->fraction.load());
            }else{std::lock_guard<std::mutex> guard(job->lock);menu.report(job->request.action==Action::CheckUpdate||job->request.action==Action::InstallUpdate?menu.tr("Atualizações","Updates"):menu.tr("Preparando e verificando","Preparing and verifying"),job->message,true,job->fraction.load());}
        }
        if(leave)break;
        // A newly displayed update prompt requires a fresh confirmation press.
        if(completed_job)k={};
        const bool was_launching=menu.showing_launch();
        auto req=menu.update(k);
        if(!was_launching && menu.showing_launch())intro_stats.reset();
        if(req.action==Action::Launch || req.action==Action::LaunchSw1)loading_stats.reset();
        bool automatic_request=menu.begin_startup_check(req.action,bool(job));
        if(automatic_request)req.action=Action::CheckUpdate;
        if(req.action==Action::Exit)break;
        if(req.action==Action::Restart){
            const std::string args="\""+menu_path+"\"";
            if(R_SUCCEEDED(envSetNextLoad(menu_path.c_str(),args.c_str()))){leave=true;break;}
            menu.offer_restart();
        }else if(req.action==Action::ListDonors){
            lfs_set_allow_exploit_manual(menu.allow_exploit_manual()?1:0);
            uint64_t ids[64]{};char names[64][80]{};
            const uint64_t gtid=req.id.empty()?0:std::strtoull(req.id.c_str(),nullptr,16);
            const bool is_sw2_title=(gtid>>56)==0x04;
            int dkind=is_sw2_title?2:1,daspace=-1;
            if(!req.id.empty()){
                nx2link::Sw1ExtractInfo ex{};
                if(nx2link::read_extracted_sw1_info(std::filesystem::u8path(Flow::OnCard(std::string(Flow::kHome)+"/"+req.id+"/game")),ex)){
                    if(ex.kind>0)dkind=(is_sw2_title&&ex.kind==1)?2:ex.kind;
                    daspace=ex.aspace;
                }
            }
            const int n=lfs_titles(dkind,daspace,gtid,0,ids,names,64);
            std::vector<DonorEntry> list;
            for(int i=0;i<n;++i)list.push_back({ids[i],names[i]});
            menu.open_donors(std::move(list));
        }else if(req.action==Action::Logs){
            std::ifstream in("sdmc:/switch/n-launcher/logs/menu-operation.log",std::ios::binary);std::string tail;
            if(in){in.seekg(0,std::ios::end);std::streamoff bytes=in.tellg();in.seekg(bytes>8192?bytes-8192:0);tail.assign(std::istreambuf_iterator<char>(in),{});}
            menu.report(menu.tr("Última operação","Last operation"),tail.empty()?menu.tr("Nenhum registro disponível ainda.","No logs available yet."):tail);
        }else if(req.action==Action::Launch&&(!envHasNextLoad()||smGetServiceOverride(smEncodeName("ldr:ro"))==INVALID_HANDLE)){
            menu.report(menu.tr("Sessão necessária","Session required"),menu.tr("Abra pelo hbmenu com kaiHEN ativo. Esta homebrew utiliza a sessão existente; ela não instala ou reativa o kaiHEN.","Launch through hbmenu with kaiHEN active. This homebrew uses the existing session; it does not install or reactivate kaiHEN."));
        }else if(req.action==Action::Launch&&!begin_launch_trace(Flow::OnCard(req.path))){
            menu.report(menu.tr("Não foi possível iniciar","Could not start"),menu.tr("Não foi possível preservar o registro de abertura no SD. Confira o espaço livre e os arquivos de logs.","Could not write the launch trace to the SD card. Check free space and log files."));
        }else if(req.action!=Action::None){
            job=std::make_unique<Job>();job->request=req;job->automatic=automatic_request;job->english=menu.is_english();job->beta=menu.beta_channel();job->executable=std::filesystem::u8path(menu_path);if(req.action==Action::InstallUpdate)job->manifest=pending_update;
            auto rc=threadCreate(&job->thread,work,job.get(),nullptr,0x40000,0x2c,-2);
            if(R_SUCCEEDED(rc)){rc=threadStart(&job->thread);if(R_FAILED(rc))threadClose(&job->thread);}
            if(R_FAILED(rc)){job.reset();if(automatic_request)menu.finish_auto_check(true);else menu.report(menu.tr("Não foi possível iniciar","Could not start"),menu.tr("A operação não começou. Seus arquivos não foram alterados.","The operation did not start. Your files were not modified."));}
            else{
                menu.report(automatic_request?menu.tr("Verificando atualizações ao abrir","Checking for updates on startup"):menu.tr("Iniciando verificação","Starting verification"),menu.tr("Aguarde…","Please wait…"),true);

            }
        }
        if(was_launching&&!menu.showing_launch()&&!k.b&&!completed_job)menu.signal_error();
        FrameStats* stats=menu.showing_launch()?(job?&loading_stats:&intro_stats):nullptr;
        if(stats)stats->draw_start=FrameStats::Clock::now();
        menu.draw(*canvas);
        if(stats)stats->draw_end=FrameStats::Clock::now();
        if(!present(fb,*canvas,stats))break;
    }
    // Do not release shared buffers while a native worker still owns them.
    if(job){job->cancel.store(true);threadWaitForExit(&job->thread);threadClose(&job->thread);}
    if(leave)launch_trace("frontend.exit.for.next_app");
    plus_audio::close();
    framebufferClose(&fb);return 0;
}
