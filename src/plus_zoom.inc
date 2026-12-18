// SPDX-License-Identifier: GPL-2.0-or-later
// Expand the last clean launch frame, then fade out. Use a center crop
// snapshot so the transition never needs a second full framebuffer.
void zoom_frame(SwitchFrontend::Ui::Canvas& canvas,const u32* src,float t){
    const float z=std::clamp(t,0.f,1.f);
    const float inv=1.f*std::exp(-1.86f*z*z*z);
    const int light=std::clamp(int((1-z)*768),0,256);
    int xs[1280];
    for(int x=0;x<1280;++x)xs[x]=std::clamp(int(448+(x-640)*inv),0,895);
    for(int y=0;y<720;++y){
        auto* row=canvas.Data()+y*1280;
        auto* from=src+896*std::clamp(int(256+(y-329-31*z*z)*inv),0,511);
        for(int x=0;x<1280;++x){
            const u32 v=from[xs[x]];
            const u32 rb=(((v&0xff00ffu)*light)>>8)&0xff00ffu;
            const u32 g=(((v&0xff00u)*light)>>8)&0xff00u;
            row[x]=0xff000000u|rb|g;
        }
    }
}
