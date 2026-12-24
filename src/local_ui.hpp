#pragma once

#include "local_garage.hpp"
#include "local_session.hpp"
#include "ui_draw.hpp"
#include <cstdio>
#include <string>

namespace localUi {
using Color = glm::vec4;
constexpr Color navy{.044f,.067f,.113f,1}, paper{.96f,.98f,1,1}, soft{.68f,.75f,.82f,1};
constexpr Color accents[]={{.08f,.53f,1,1},{1,.34f,.085f,1}};
constexpr Color green{.29f,.95f,.66f,1};
constexpr auto display = UiFont::Display;

struct Devices {
    bool keyboard, online[2];
};

inline void center(UiDraw& ui,std::string_view text,float x,float y,float size,Color color,UiFont font=UiFont::Label) {
    ui.text(text,{x-ui.measure(text,size,font)*.5f,y},size,color,font);
}

inline void arrows(UiDraw& ui,float x,float y,float w,Color c) {
    for(float side:{-1.f,1.f}) {
        const glm::vec2 p{x+side*w*.5f,y};
        for(float dy:{-6.f,6.f}) ui.line(p,p+glm::vec2(-6*side,dy),2.6f,c);
    }
}

inline void preview(LocalSession& pair,const LocalGarage& garage,float time) {
    pair.reset(garage.setups());
    for(int i=0;i<2;++i) {
        auto& car=pair.players[i];
        const float side=i?1.f:-1.f;
        car.position.z=side*3.15f;
        car.heading=side*(2.05f+.09f*std::sin(time*.68f));
    }
}

inline void garage(UiDraw& ui,const LocalGarage& g,Devices devices) {
    ui.rect({0,0,1280,48},navy);
    center(ui,"LOCAL MULTIPLAYER     /     GARAGE",640,11,21,paper,display);
    ui.rect({0,344,1280,376},navy);
    ui.rect({639,48,2,648},{.28f,.4f,.54f,.36f});
    for(int i=0;i<2;++i) {
        const auto& p=g.players[i];
        const auto& setup=p.setup;
        const auto& engine=engineSpec(p.model,setup.engine);
        float x=i*640.f;
        Color accent=accents[i];
        const bool key=i==0 && devices.keyboard;
        ui.rect({x,48,640,6},accent);
        ui.rounded({x+34,75,70,50},8,accent);
        center(ui,i?"P2":"P1",x+69,78,42,paper,display);
        auto name=carSpec(p.model).name;
        ui.text(name,{x+119,64},56,navy,display);
        const auto power=std::to_string(std::lround(peakHorsepower(engine)*intakeMultiplier(p.model,setup)))+" HP";
        ui.text(power,{x+602-ui.measure(power,31,display),83},31,navy,display);
        if (p.row==0 && !p.ready) arrows(ui,x+320,226,572,navy);
        ui.rect({x,340,640,4},accent);
        constexpr std::array labels{"Car","Red","Green","Blue","Hood intake","Wing","Splitter","Engine"};
        const bool toggles[]={setup.hoodIntake,setup.wing,setup.splitter};
        for(int r=0;r<8;++r) {
            const float y=353+32.f*r;
            const bool selected=!p.ready && p.row==r;
            if(selected) ui.rounded({x+22,y,596,31},6,accent);
            else if(r%2==0) ui.rounded({x+22,y,596,31},6,{.095f,.13f,.185f,1});
            ui.text(labels[r],{x+40,y+3},20,selected?paper:soft);
            std::string value;
            if(r==0) value=name;
            else if(r<=3) {
                const int channel=r-1, v=setup.paint[channel];
                value=std::to_string(v);
                Color lo(glm::vec3(setup.paint)/255.f,1),hi=lo;
                lo[channel]=0; hi[channel]=1;
                ui.roundedGradient({x+204,y+11,274,9},4,lo,hi,true);
                ui.circle({x+204+274*v/255.f,y+15.5f},7,paper);
            } else if(r<7) value=!p.parts[r-4]?"Unavailable":toggles[r-4]?"On":"Off";
            else value=engine.name;
            if(selected) arrows(ui,x+386,y+15,390,paper);
            ui.text(value,{x+560-ui.measure(value,20),y+3},20,paper);
        }
        const bool focused=p.row==8 && !p.ready;
        ui.rounded({x+22,617,596,44},7,p.ready?green:focused?accent:Color(.15f,.20f,.27f,1));
        center(ui,!devices.online[i]?"RECONNECT CONTROLLER":p.ready?"READY!":focused?"CONFIRM READY":"READY",
               x+320,623,28,p.ready?navy:paper,display);
        center(ui,key?"Arrows  Adjust      Enter  Confirm      Esc  Back":"D-pad  Adjust      A  Confirm      B  Back",
               x+320,678,18,soft);
    }
}

inline void maps(UiDraw& ui,const LocalGarage& g,Devices devices) {
    ui.rect({0,0,1280,48},navy);
    center(ui,"LOCAL MULTIPLAYER     /     MAP SELECT",640,11,21,paper,display);
    ui.text("Choose a map",{68,85},72,navy,display);
    ui.rounded({66,195,445,99},13,navy);
    ui.rounded({66,195,9,99},4,accents[0]);
    ui.text("Red Mesa Dragway",{93,206},42,paper,display);
    ui.text("Quarter mile   /   Head-to-head",{95,257},20,soft);
    for(int i=0;i<2;++i) {
        const float y=337+78.f*i;
        ui.rounded({66,y,445,68},10,navy);
        ui.rounded({80,y+12,58,44},7,accents[i]);
        center(ui,i?"P2":"P1",109,y+16,31,paper,display);
        ui.text(carSpec(g.players[i].model).name,{154,y+11},34,paper,display);
        ui.circle({474,y+34},14,Color(glm::vec3(g.players[i].setup.paint)/255.f,1));
    }
    ui.rounded({540,191,674,386},14,navy);
    ui.mapPreview({549,199,656,369},Course::DragStrip);
    ui.rounded({66,507,445,70},10,accents[0]);
    center(ui,!devices.online[0]||!devices.online[1]?"Reconnect controller":devices.keyboard?
           "Enter    Start race":"A    Start race",288,521,35,paper,display);
    ui.text(devices.keyboard?"Esc   Back to garage":"B   Back to garage",{68,633},23,navy);
}

inline void race(UiDraw& ui,const LocalGarage& g,const LocalSession& session,Devices devices,
                 const std::array<std::string,2>& stage,const std::array<std::string,2>& reverse) {
    const auto winner=session.winner();
    for(int i=0;i<2;++i) {
        float x=i?890.f:28.f;
        const auto& car=session.players[i];
        const auto& lane=session.lanes[i];
        const auto& model=g.players[i].model;
        const Color accent=accents[i];
        ui.rounded({x,573,362,121},11,{.025f,.047f,.079f,.94f});
        ui.rounded({x+13,586,54,36},6,accent);
        center(ui,i?"P2":"P1",x+40,588,28,paper,display);
        ui.text(carSpec(model).name,{x+79,583},32,paper,display);
        const bool finished=lane.phase==DragRace::Phase::Finished;
        const auto speed=std::to_string(std::lround(finished?lane.trapMph:glm::length(car.velocity)*metersPerSecondToMph))+" MPH";
        ui.text(speed,{x+346-ui.measure(speed,26,display),589},26,paper,display);
        const float progress=finished?1.f:glm::clamp(car.position.x/dragFinish,0.f,1.f);
        ui.rect({x+15,632,332,5},{.2f,.25f,.29f,1});
        ui.rect({x+15,632,332*progress,5},accent);
        std::string info;
        char line[96];
        if(!devices.online[i]) info="Reconnect controller";
        else if(lane.phase==DragRace::Phase::Fouled) info=lane.leftLane?"Out of lane":"False start";
        else if(!session.signal()) info=car.launchStaged?"Staged  /  Waiting for rival":"Hold "+stage[i]+" to stage";
        else if(lane.reaction<0) info="Release "+reverse[i]+" on green";
        else {
            std::snprintf(line,sizeof line,"ET  %.3f s      RT  %.3f s",lane.elapsedTime,lane.reaction);
            info=line;
        }
        ui.text(info,{x+17,650},20,car.launchStaged?green:paper);
    }
    const bool disconnected=!devices.online[0]||!devices.online[1];
    const int signal=session.signal();
    const float lead=session.players[0].position.x-session.players[1].position.x;
    std::string title;
    if(disconnected) title="RACE PAUSED";
    else if(winner>=0) title=winner==3?"NO FINISH":winner==2?"DEAD HEAT":winner?"P2 WINS":"P1 WINS";
    else if(signal==0) title="STAGE BOTH CARS";
    else if(signal<4) title="HOLD FOR GREEN";
    else if(std::abs(lead)<1) title="GO!";
    else title=std::string(lead>0?"P1":"P2")+"   +"+std::to_string(std::lround(std::abs(lead)))+" M";
    ui.rounded({437,596,406,98},11,navy);
    center(ui,title,640,605,38,winner==0||winner==1?accents[winner]:signal==4?green:paper,display);
    center(ui,disconnected?"Reconnect controller to continue":winner>=0?(devices.keyboard?"Enter   Rematch      Esc   Pause":"A   Rematch      +   Pause"):
           (devices.keyboard?"Red Mesa Dragway     /     Esc   Pause":"Red Mesa Dragway     /     +   Pause"),640,656,17,soft);
}
} // namespace localUi
