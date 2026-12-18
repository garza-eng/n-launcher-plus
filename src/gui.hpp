// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "library.h"
#include "nx2link/profile.hpp"
#include "ui_views.h"
#include <map>
#include <vector>
#include <cstdint>
#include <chrono>

namespace nlauncher {
struct Keys {bool a{},b{},x{},y{},plus{},minus{},l{},r{},zr{},up{},down{},left{},right{},zl{},pad_left{},pad_right{},l3{},r3{};};
enum class Action {None, Launch, LaunchSw1, ListDonors, Inspect, Prepare, Probe, Logs, CheckUpdate, InstallUpdate, Restart, Exit};
struct DonorEntry {std::uint64_t id{};std::string name;};
struct ModEntry {std::string name;bool enabled{};};
struct Request {Action action{};std::string path;std::string id;std::string title;nx2link::MemoryProfile memory{};std::string update_path{};std::vector<std::string> dlc_paths{};bool dlc_off{};};
class Menu {
public:
    enum class Cue {Move,Select,Back,Tab,Favorite,Error,Launch,Stop,Slide,Snap,Custom};
    void (*play)(Cue,int)=nullptr;
    bool audio_ready=false;
    void remember_play(bool rollback=false);
    void launch_progress(float value){progress=value;}
    void draw_launch_clean(SwitchFrontend::Ui::Canvas&);
    void signal_error(){sound(Cue::Error);}
    void start();
    void startup_chime();
    bool intro_active_now()const{return intro_active;}
    void begin_intro(SwitchFrontend::Ui::Canvas&);
    bool draw_intro(SwitchFrontend::Ui::Canvas&,bool skip);
    bool custom_ready=false;
    bool wants_custom()const{return startup==9;}
    struct Storage {std::uint64_t free_bytes{},total_bytes{};};
    Storage (*read_storage)()=nullptr;
    void start_launch_animation();
    bool animate_before_launch=false;
    bool showing_launch()const{return launch_active;}
    Request update(Keys keys);
    void draw(SwitchFrontend::Ui::Canvas& canvas);
    void report(std::string title,std::string detail,bool busy=false,float fraction=-1);
    void offer_update(const std::string& version,uint64_t size);
    void offer_restart();
    void open_donors(std::vector<DonorEntry> list);
    void finish_auto_check(bool failed,bool canceled=false);
    bool startup_updates_enabled()const{return automatic_updates;}
    bool is_english()const{return english;}
    bool beta_channel()const{return beta_updates;}
    bool allow_exploit_manual()const{return allow_exploit_donors;}
    std::string game_language_code()const;
    const char* tr(const char* pt,const char* en)const{return english?en:pt;}
    bool begin_startup_check(Action requested,bool operation_active);
    bool in_library()const{return screen==Screen::Library;}
    void finish_job(std::string title,std::string detail);
    bool busy() const{return working;}
    bool wants_cancel() const{return cancel;}
private:
    Request request(Action);
    void open_memory();
    void open_update_picker();
    void load_update_entries();
    void load_game_mods(const Flow::Game& g);
    void save_game_mods(const Flow::Game& g);
    void show_mods_help(const Flow::Game& g);
    std::string display_title(const Flow::Game&)const;
    void save_appearance(bool,const std::string&);
    void open_covers();
    void show_cover();
    Flow::Settings appearance;
    std::vector<SwitchFrontend::Ui::u32> preview;
    std::vector<std::string> cover_files;
    std::string draft;
    std::size_t caret{};
    unsigned blink_start{};
    bool persist(Flow::Settings,bool quiet=false);
    Request handle(Keys);
    void sound(Cue);
    void begin_typing(int,std::string);
    void finish_typing(std::string);
    void view_input(Keys);
    void view_draw(SwitchFrontend::Ui::Canvas&);
    void clear_view();
    void rebuild_view(std::string keep={});
    void read_preferences();
    std::string group_name(int)const;
    const char* sort_label()const;
    bool filtered()const{return hidden_only||played_only||favorites_only||active_group||!query.empty();}
    std::vector<Flow::Game> catalog;
    std::vector<int> groups;
    std::string query;
    bool played_only=false,menu_audio=true,launch_audio=true,assign_group=false,favorites_only=false,play_written=false;
    int columns=5,volume=70,view_row=0,group_row=0,active_group=0,typing=0,sort_mode=0,audio_row=0;
    bool first_tab(const Flow::Game&)const;
    void sort_shelf(std::vector<Flow::Game>&)const;
    void relocate(int);
    bool from_edit{};
    int edit_row{},move_start{};
    int letter{},cover_index{};
    bool lower_case{};
    Storage storage{};
    int last_focus=-1;
    bool last_tab=false;
    std::chrono::steady_clock::time_point focus_start{};
    bool intro_active=false;
    std::chrono::steady_clock::time_point intro_origin{};
    void render_intro(SwitchFrontend::Ui::Canvas&,float);
    void draw_page(SwitchFrontend::Ui::Canvas&,bool header=true);
    void visual_input(Keys);
    void load_wall();
    void close_session();
    Flow::Settings before_session;
    std::vector<SwitchFrontend::Ui::u32> wall,previous;
    std::chrono::steady_clock::time_point motion_start{};
    bool light=false,transition=false,slide=false,has_frame=false;
    bool hidden_only=false,recent_row=false,blur=false,reflection=true;
    int speed=1,startup=0,preview_sound=0,rgb_row=0;
    int rgb[3]={80,226,184};
    unsigned random_state=0;
    std::vector<int> recent;
    void refresh_recent();
    void choose_random();
    void use_palette();
    void draw_stats(SwitchFrontend::Ui::Canvas&);
    void draw_title(SwitchFrontend::Ui::Canvas&,int,int,int,const std::string&,long long);
    int tint=0,visual_row=0;
    unsigned long edit_minutes=0;
    void scan();void folders();void save();
    void text(SwitchFrontend::Ui::Canvas&,int,int,std::string_view,int=20,SwitchFrontend::Ui::u32=0);
    std::string fit(std::string,int,int);
    std::vector<std::string> message_lines();
    bool switch1_tab=false, initial_scan=true;
    int other_selection=0;
    std::vector<Flow::Game> games, other_games;
    bool tabs_dirty=false;
    std::map<std::string,unsigned> badge_flags;
    struct CachedCover {
        int size{};
        std::vector<SwitchFrontend::Ui::u32> library,editor;
    };
    std::map<std::string,CachedCover> icons;
    SwitchFrontend::Ui::Font font;
    std::string folder{Flow::kDefaultGames},picker{ "/" },title,detail;
    std::vector<std::string> dirs;
    enum class Screen {Library,Picker,Options,Message,Memory,Donor,Mods,DeleteConfirm,UpdatePicker,Update,Restart,Settings,Rename,Cover,Edit,Move,Audio,View,Groups,RemoveGroup,Visual,PlayTime,Stats,RGB} screen{Screen::Library};
    int selected{},cursor{},folder_cursor{},memory_cursor{},settings_cursor{},donor_cursor{},mods_cursor{},upd_cursor{},delete_cursor{},game_lang{};
    std::string upd_picker{"/"};
    std::vector<std::string> upd_entries;
    std::vector<DonorEntry> donors;
    std::vector<ModEntry> mod_entries;
    std::string donor_reqs;
    std::uint64_t selected_donor{};
    nx2link::MemoryProfile memory{};std::string update_version;uint64_t update_size{};
    bool launch_active{},opening{};
    std::chrono::steady_clock::time_point launch_origin{};
    Request prepare_selected();
    bool working{},cancel{},automatic_updates{true},startup_check_pending{true},english{},beta_updates{},opt_sd_saves{true},opt_standin{true},opt_debug_log{},allow_exploit_donors{};unsigned opt_gpu_mb{};float progress{-1};
    std::string update_notice;
    std::size_t message_scroll{};unsigned frames{};
};
}
