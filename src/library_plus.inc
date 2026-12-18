// SPDX-License-Identifier: GPL-2.0-or-later
// Included in gui.cpp inside nlauncher. Views are derived from the last scan.
namespace {
std::string folded(std::string a){
    for(char& ch:a)if(ch>='A'&&ch<='Z')ch=char(ch+32);
    for(const auto& pair:{"é","É","è","ê","ë"}){
        size_t i=0;
        while((i=a.find(pair,i))!=std::string::npos)a.replace(i,2,"e");
    }
    return a;
}
std::string group_key(int id){return "collection_"+std::to_string(id);}
std::string member_key(int id){return "member_"+std::to_string(id)+"_";}
unsigned long number(const Flow::Settings& s,const std::string& k,unsigned long fallback=0){
    const auto it=s.find(k);
    if(it==s.end()||it->second.empty())return fallback;
    char* end=nullptr;
    auto n=std::strtoul(it->second.c_str(),&end,10);
    return *end?fallback:n;
}
}
std::string Menu::group_name(int id)const{
    auto it=appearance.find(group_key(id));
    return it==appearance.end()?"":it->second;
}
const char* Menu::sort_label()const{
    const char* labels[]={tr("Manual","Manual"),"A - Z",tr("Jogados recentemente","Recently played"),tr("Adicionados recentemente","Recently added")};
    return labels[sort_mode];
}
void Menu::rebuild_view(std::string keep){
    if(tabs_dirty){scan();return;}
    games.clear();other_games.clear();
    const auto find=folded(query);
    for(const auto& g:catalog){
        const auto id=appearance_id(g);
        if(bool(appearance.count("hidden_"+id))!=hidden_only)continue;
        if(played_only&&!appearance.count("played_"+id))continue;
        if(favorites_only&&!appearance.count("fav_"+id))continue;
        if(active_group&&!appearance.count(member_key(active_group)+id))continue;
        if(!find.empty()&&folded(display_title(g)).find(find)==std::string::npos&&
           folded(g.title).find(find)==std::string::npos)continue;
        (first_tab(g)==switch1_tab?games:other_games).push_back(g);
    }
    sort_shelf(games);sort_shelf(other_games);
    selected=std::clamp(selected,0,std::max(0,int(games.size())-1));
    other_selection=std::clamp(other_selection,0,std::max(0,int(other_games.size())-1));
    if(!keep.empty())for(int i=0;i<int(games.size());++i)
        if(appearance_id(games[i])==keep){selected=i;break;}
    refresh_recent();
    last_focus=-1;
}
void Menu::read_preferences(){
    columns=int(std::clamp(number(appearance,"grid",5),3ul,6ul));
    sort_mode=int(std::min(3ul,number(appearance,"sort")));
    menu_audio=number(appearance,"menu_sound",1)!=0;
    launch_audio=number(appearance,"launch_sound",1)!=0;
    volume=int(std::min(100ul,number(appearance,"volume",70)));
    recent_row=number(appearance,"recents")!=0;
    blur=number(appearance,"blur")!=0;
    reflection=number(appearance,"reflection",1)!=0;
    speed=int(number(appearance,"speed",1)%4);
    startup=int(number(appearance,"startup")%10);
    for(int i=0;i<3;++i)rgb[i]=int(number(appearance,"rgb"+std::to_string(i),i==0?80:i==1?226:184)%256);
    groups.clear();
    for(int i=1;i<=64;++i)if(!group_name(i).empty())groups.push_back(i);
    if(group_name(active_group).empty())active_group=0;
}
void Menu::remember_play(bool rollback){
    if(games.empty())return;
    auto cfg=appearance;
    auto key="played_"+appearance_id(games[selected]);
    if(rollback){
        if(!play_written)return;
        cfg=before_session;
        play_written=false;
        persist(std::move(cfg),true);
    }else{
        before_session=appearance;
        const auto id=appearance_id(games[selected]);
        cfg["runs_"+id]=std::to_string(number(cfg,"runs_"+id)+1);
        cfg["active_game"]=id;
        cfg["last_"+id]=cfg["active_time"]=std::to_string(std::time(nullptr));
        cfg[key]=cfg["sequence"]=std::to_string(number(appearance,"sequence")+1);
        play_written=persist(std::move(cfg),true);
    }
}
void Menu::begin_typing(int mode,std::string value){
    typing=mode;draft=std::move(value);caret=draft.size();
    blink_start=frames;letter=0;lower_case=false;screen=Screen::Rename;
}
void Menu::finish_typing(std::string value){
    const int mode=typing;
    typing=0;
    if(mode==0){save_appearance(false,value);return;}
    if(mode==1){
        query=value;screen=Screen::Library;selected=other_selection=0;rebuild_view();return;
    }
    screen=Screen::Groups;
    if(value.empty())return;
    int id=mode==3?groups[group_row-1]:1;
    if(mode==2)while(id<=64&&!group_name(id).empty())++id;
    if(id>64){report("Collections","64 collections maximum.");return;}
    for(int n:groups)if(n!=id&&folded(group_name(n))==folded(value)){
        report(tr("Nome em uso","Name taken"),tr("Escolha outro nome.","Choose another collection name."));return;
    }
    auto cfg=appearance;
    cfg[group_key(id)]=value;
    if(assign_group&&mode==2)cfg[member_key(id)+appearance_id(games[selected])]="1";
    if(!persist(std::move(cfg)))return;
    read_preferences();
    group_row=1+int(std::find(groups.begin(),groups.end(),id)-groups.begin());
}
void Menu::clear_view(){
    query.clear();hidden_only=false;played_only=false;active_group=0;favorites_only=false;selected=other_selection=0;
    screen=Screen::Library;rebuild_view();
}
void Menu::view_input(Keys k){
    if(screen==Screen::Audio){
        if(k.b){screen=Screen::Settings;return;}
        if(k.up)audio_row=(audio_row+4)%5;
        if(k.down)audio_row=(audio_row+1)%5;
        if(audio_row>=3&&k.a){
            const int sound_id=audio_row==3?preview_sound+1:startup;
            if(sound_id&&play&&volume)play(sound_list[sound_id],volume);
            return;
        }
        if(audio_row==3){
            if(k.left||k.right)preview_sound=(preview_sound+(k.left?7:1))%8;
            return;
        }
        if(k.left||k.right||k.a){
            auto cfg=appearance;
            if(audio_row==4)cfg["startup"]=std::to_string((startup+(k.left?9:1))%10);
            if(audio_row==0)cfg["menu_sound"]=menu_audio?"0":"1";
            if(audio_row==1)cfg["launch_sound"]=launch_audio?"0":"1";
            if(audio_row==2)cfg["volume"]=std::to_string(std::clamp(volume+(k.left?-5:5),0,100));
            if(persist(std::move(cfg)))read_preferences();
        }
        return;
    }
    if(screen==Screen::RemoveGroup){
        if(k.b)screen=Screen::Groups;
        if(!k.a||k.b)return;
        const int id=groups[group_row-1];
        auto cfg=appearance;
        cfg.erase(group_key(id));
        const auto prefix=member_key(id);
        for(auto it=cfg.begin();it!=cfg.end();){
            if(it->first.find(prefix)==0)it=cfg.erase(it);else ++it;
        }
        if(!persist(std::move(cfg)))return;
        group_row=0;read_preferences();screen=Screen::Groups;return;
    }
    if(screen==Screen::Groups){
        const int size=int(groups.size())+1;
        if(k.b){
            std::string keep=games.empty()?"":appearance_id(games[selected]);
            screen=assign_group?Screen::Library:Screen::View;
            rebuild_view(keep);return;
        }
        if(k.up)group_row=(group_row+size-1)%size;
        if(k.down)group_row=(group_row+1)%size;
        if(k.plus){begin_typing(2,"");return;}
        if(group_row==0){
            if(k.a&&!assign_group){active_group=0;screen=Screen::Library;rebuild_view();}
            else if(k.a)begin_typing(2,"");
            return;
        }
        int id=groups[group_row-1];
        if(k.x){begin_typing(3,group_name(id));return;}
        if(k.y){screen=Screen::RemoveGroup;return;}
        if(k.a){
            if(!assign_group){active_group=id;screen=Screen::Library;selected=other_selection=0;rebuild_view();}
            else{
                auto cfg=appearance;
                const auto key=member_key(id)+appearance_id(games[selected]);
                if(cfg.count(key))cfg.erase(key);else cfg[key]="1";
                persist(std::move(cfg));
            }
        }
        return;
    }
    if(k.b){screen=Screen::Library;return;}
    if(k.y){choose_random();return;}
    if(k.plus){screen=Screen::Stats;return;}
    if(k.minus){
        const bool show=!hidden_only;
        query.clear();active_group=0;played_only=favorites_only=false;
        hidden_only=show;screen=Screen::Library;selected=other_selection=0;rebuild_view();return;
    }
    if(k.x){
        if(!played_only){
            auto cfg=appearance;cfg["sort"]="2";
            if(!persist(std::move(cfg)))return;
            read_preferences();
        }
        played_only=!played_only;screen=Screen::Library;
        selected=other_selection=0;rebuild_view();return;
    }
    if(k.up)view_row=(view_row+5)%6;
    if(k.down)view_row=(view_row+1)%6;
    if(!k.a&&!k.left&&!k.right)return;
    if(view_row==0){begin_typing(1,query);return;}
    if(view_row==1){favorites_only=!favorites_only;screen=Screen::Library;selected=other_selection=0;rebuild_view();return;}
    if(view_row==2){assign_group=false;group_row=0;screen=Screen::Groups;return;}
    if(view_row==5){clear_view();return;}
    auto cfg=appearance;
    int d=k.left?3:1;
    if(view_row==3)cfg["sort"]=std::to_string((sort_mode+d)%4);
    else cfg["grid"]=std::to_string(3+(columns-3+d)%4);
    const std::string keep=games.empty()?"":appearance_id(games[selected]);
    if(persist(std::move(cfg))){read_preferences();rebuild_view(keep);}
}
void Menu::view_draw(Canvas& c){
    auto row=[&](int i,bool active,const std::string& label,const std::string& value){
        int y=194+56*i;
        c.FillRoundRect(265,y,750,48,10,active?accent:bg);
        text(c,284,y+31,fit(label,336,20),20,active?bg:white);
        text(c,635,y+31,fit(value,355,18),18,active?bg:muted);
    };
    auto toggle=[&](bool active){return active?tr("Sim","On"):tr("Não","Off");};
    if(screen==Screen::Audio){
        text(c,270,171,tr("Sons","Sound"),26);
        row(0,audio_row==0,tr("Menu","Menu sounds"),toggle(menu_audio));
        row(1,audio_row==1,tr("Abertura","Launch sounds"),toggle(launch_audio));
        row(2,audio_row==2,tr("Volume","Volume"),std::to_string(volume)+"%");
        row(3,audio_row==3,tr("Ouvir efeito","Preview effect"),sound_names[preview_sound+1]);
        row(4,audio_row==4,tr("Som inicial","Startup sound"),startup?sound_names[startup]:tr("Não","Off"));
        c.FillRoundRect(282,480,710,10,5,line);
        if(volume)c.FillRoundRect(282,480,710*volume/100,10,std::min(5,volume*3),accent);
        text(c,282,527,!audio_ready?tr("Som indisponível","Audio output unavailable"):
            startup==9&&!custom_ready?tr("Use startup.wav mono 48 kHz / 16 bit","Add startup.wav · 48 kHz mono 16-bit PCM"):
            tr("A  Ouvir     ·     Pebble + Mist","A  Preview     ·     Pebble + Mist"),17,muted);
        text(c,273,574,tr("Esq / Dir  Ajustar     B  Voltar","Left / Right  Adjust     B  Back"),18,accent);
    }else if(screen==Screen::RemoveGroup){
        text(c,270,171,tr("Excluir coleção?","Delete collection?"),26);
        text(c,280,251,fit(group_name(groups[group_row-1]),690,23),23,white);
        text(c,280,316,tr("Os jogos não serão apagados.","Your games will stay in the library."),19,muted);
        text(c,273,574,tr("A  Excluir     B  Cancelar","A  Delete collection     B  Cancel"),18,accent);
    }else if(screen==Screen::Groups){
        text(c,270,170,assign_group?tr("Organizar jogo","Add or remove game"):tr("Coleções","Collections"),26);
        text(c,852,169,std::to_string(group_row/6+1)+" / "+std::to_string(groups.size()/6+1),17,muted);
        const int first=group_row/6*6;
        for(int i=first;i<std::min(first+6,int(groups.size())+1);++i){
            if(!i){row(0,!group_row,assign_group?tr("Nova coleção","New collection"):tr("Todos","All collections"),"");continue;}
            int id=groups[i-1],count=0;
            for(const auto& g:catalog)if(appearance.count(member_key(id)+appearance_id(g)))++count;
            bool member=assign_group&&appearance.count(member_key(id)+appearance_id(games[selected]));
            row(i-first,i==group_row,group_name(id),(member?tr("Incluído   ","Added   "):"")+std::to_string(count)+tr(" jogos"," games"));
        }
        text(c,273,574,tr("A  Escolher    +  Nova    X  Renomear    Y  Excluir    B  Voltar","A  Select    +  New    X  Rename    Y  Delete    B  Back"),17,accent);
    }else{
        text(c,270,170,tr("Biblioteca","Library view"),26);
        text(c,724,168,played_only?tr("X  Mostrar todos","X  Include unplayed"):tr("X  Jogados recentemente","X  Recently played"),17,accent);
        row(0,view_row==0,tr("Pesquisar","Search"),query.empty()?tr("Título","Game title"):query);
        row(1,view_row==1,tr("Só favoritos","Favorites only"),toggle(favorites_only));
        row(2,view_row==2,tr("Coleções","Collections"),active_group?group_name(active_group):tr("Todas","All"));
        row(3,view_row==3,tr("Ordenar","Sort"),sort_label());
        row(4,view_row==4,tr("Grade","Grid"),std::to_string(columns)+tr(" por linha"," per row"));
        row(5,view_row==5,tr("Limpar filtros","Clear filters"),"");
        text(c,273,574,tr("Y  Sortear     −  Ocultos     +  Estatísticas     B  Voltar","Y  Random     −  Hidden games     +  Statistics     B  Back"),17,accent);
    }
}
