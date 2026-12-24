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

inline constexpr std::array localCourses{Course::DragStrip, Course::DustlineOval, Course::MmorpZone};
inline UiBox courseRow(int i) { return {66,190+101.f*i,445,91}; }
inline constexpr UiBox startButton{66,507,445,70};

inline void maps(UiDraw& ui,const LocalGarage& g,Devices devices,Course selected) {
    ui.rect({0,0,1280,48},navy);
    center(ui,"LOCAL MULTIPLAYER     /     MAP SELECT",640,11,21,paper,display);
    ui.text("Choose a map",{68,85},72,navy,display);
    constexpr std::array names{"Orange Autos Test Track","Dustline Oval","MMORP Zone"};
    for(int i=0;i<3;++i) {
        auto box=courseRow(i);
        const bool active=selected==localCourses[i];
        ui.rounded(box,12,active?accents[0]:navy);
        ui.text(names[i],{90,box.y+7},i?39:34,paper,display);
        ui.text(i?"Time trial   /   Split screen":"Quarter mile   /   Head-to-head",
                {92,box.y+54},20,active?paper:soft);
    }
    for(int i=0;i<2;++i) {
        const float x=540+343.f*i;
        ui.rounded({x,108,331,65},10,navy);
        ui.rounded({x+11,119,57,43},7,accents[i]);
        center(ui,i?"P2":"P1",x+39,123,30,paper,display);
        ui.text(carSpec(g.players[i].model).name,{x+80,122},29,paper,display);
        ui.circle({x+302,140},13,Color(glm::vec3(g.players[i].setup.paint)/255.f,1));
    }
    ui.rounded({540,191,674,386},14,navy);
    ui.mapPreview({549,199,656,369},selected);
    ui.rounded(startButton,10,navy);
    center(ui,!devices.online[0]||!devices.online[1]?"Reconnect controller":devices.keyboard?
           "Enter    Start":"A    Start",288,521,35,paper,display);
    ui.text(devices.keyboard?"Esc   Back to garage":"B   Back to garage",{68,633},23,navy);
    if(selected!=Course::DragStrip)
        center(ui,"Cross the line to start timing. Cars pass through each other.",877,633,20,navy);
}

inline std::string number(float value,bool speed=false) {
    if (value<0) return "--";
    char text[32];
    std::snprintf(text,sizeof text,speed?"%.1f MPH":"%.3f s",value);
    return text;
}

inline void results(UiDraw& ui,const LocalGarage& garage,const LocalSession& session,Devices devices) {
    using Phase=DragRace::Phase;
    const int winner=session.winner();
    ui.rect(ui.viewportBounds(),{.014f,.025f,.05f,.68f});
    ui.rounded({112,63,1056,592},18,navy);
    center(ui,"ORANGE AUTOS TEST TRACK     /     QUARTER MILE",640,89,21,soft);
    center(ui,winner==3?"NO FINISH":winner==2?"DEAD HEAT":winner?"PLAYER 2 WINS":"PLAYER 1 WINS",
           640,116,62,paper,display);
    constexpr std::array labels{"Total time","1/4 mile","Reaction","0-60 MPH","1/8 mile","Finish speed"};
    for(int row=0;row<int(labels.size());++row) {
        const float y=288+46.f*row;
        if(!(row%2)) ui.rounded({145,y,990,45},6,{.09f,.13f,.19f,1});
        ui.text(labels[row],{168,y+8},23,row?soft:green);
    }
    for(int col=0;col<2;++col) {
        const int i=winner==1?1-col:col;
        const auto& lane=session.lanes[i];
        const float x=570+373.f*col;
        const bool finished=lane.phase==Phase::Finished;
        const char* place=lane.timedOut?"DNF":!finished?"FALSE START":col && winner!=2?"2ND":"1ST";
        ui.rounded({x-171,201,342,75},9,accents[i]);
        center(ui,std::string(place)+(i?"    /    P2":"    /    P1"),x,206,29,paper,display);
        center(ui,carSpec(garage.players[i].model).name,x,243,20,paper);
        const float values[]={finished?lane.total():-1.f,finished?lane.elapsedTime:-1.f,
                              lane.reaction,lane.zeroToSixty,lane.eighthMile,finished?lane.trapMph:-1.f};
        for(int row=0;row<int(labels.size());++row)
            center(ui,number(values[row],row==5),x,293+46.f*row,28,row?paper:green,display);
    }
    const bool both=session.lanes[0].phase==Phase::Finished && session.lanes[1].phase==Phase::Finished;
    if(both && winner!=2)
        center(ui,"Winning margin   "+number(std::abs(session.lanes[0].total()-session.lanes[1].total())),640,573,21,green);
    else center(ui,"Total time includes reaction time",640,573,20,soft);
    center(ui,!devices.online[0]||!devices.online[1]?"Reconnect controller":
           devices.keyboard?"Enter   Rematch          Esc   Pause":"A   Rematch          +   Pause",640,610,20,paper);
}

inline void race(UiDraw& ui,const LocalGarage& g,const LocalSession& session,Devices devices,
                 const std::array<std::string,2>& stage,const std::array<std::string,2>& reverse) {
    if(session.winner()>=0) return results(ui,g,session,devices);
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
    else if(session.lanes[0].phase==DragRace::Phase::Finished) title="P1 FINISHED";
    else if(session.lanes[1].phase==DragRace::Phase::Finished) title="P2 FINISHED";
    else if(signal==0) title="STAGE BOTH CARS";
    else if(signal<4) title="HOLD FOR GREEN";
    else if(std::abs(lead)<1) title="GO!";
    else title=std::string(lead>0?"P1":"P2")+"   +"+std::to_string(std::lround(std::abs(lead)))+" M";
    ui.rounded({437,596,406,98},11,navy);
    center(ui,title,640,605,38,signal==4?green:paper,display);
    center(ui,disconnected?"Reconnect controller to continue":
           (devices.keyboard?"Orange Autos Test Track     /     Esc   Pause":"Orange Autos Test Track     /     +   Pause"),640,656,17,soft);
}
} // namespace localUi
