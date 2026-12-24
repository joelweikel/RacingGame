#pragma once
#include "dashboard.hpp"

void dragOverlay(UiDraw& u,const DragRace& drag,float y=598){
    using Phase=DragRace::Phase;
    const char* stage="QUARTER MILE";
    char result[96]="Hold ZR + ZL to stage";
    if(drag.phase==Phase::Countdown || (drag.phase==Phase::Racing && drag.reaction<0)) {
        stage=drag.signal()==4?"GO!":"HOLD FOR GREEN";
        snprintf(result,sizeof result,"Release ZL on green");
    } else if(drag.phase==Phase::Fouled) {
        stage=drag.leftLane?"OUT OF LANE":"FALSE START";
        snprintf(result,sizeof result,"A   Retry");
    } else if(drag.phase!=Phase::Waiting) {
        stage=drag.phase==Phase::Finished?"FINISH     A   Retry":"QUARTER MILE";
        snprintf(result,sizeof result,"ET %.3f s     RT %.3f s",drag.elapsedTime,drag.reaction);
        if(drag.phase==Phase::Finished)
            snprintf(result,sizeof result,"ET %.3f s    RT %.3f s    %.1f mph",drag.elapsedTime,drag.reaction,drag.trapMph);
    }
    u.rounded({420,y,440,77},14,navy);
    centerText(u,stage,640,y+6,25,snow,bold);
    centerText(u,result,640,y+39,21,ice);
}

void drivingOverlay(UiDraw& u,const Race& race){
    if(race.paused){
        u.rect({0,0,1280,720},C(.01f,.02f,.05f,.64f));
        u.beveled({394,179,492,362},26,C(.14f,.18f,.23f,1),navy,ice,navy);
        centerText(u,maps[race.mapIndex].name,640,208,24,ice);
        centerText(u,"Race paused",640,240,64,snow,bold);
        u.roundedGradient({442,334,396,60},13,uiAccentBlue,blue);
        centerText(u,"+   Resume",640,345,30,snow,bold);
        centerText(u,"X   Main menu",640,416,24,snow);
        if(race.course()!=Course::MmorpZone)centerText(u,"Minus   Day / night",640,465,21,ice);
        return;
    }
    u.zoom=.78f;
    u.offset={1254,700};
    drawInstruments(u,{0,0},race.car,race.asset.model,true,race.seconds);
    u.zoom=1;u.offset={0,0};
    auto times=race.timer.times();
    if(race.course()==Course::DragStrip) dragOverlay(u,race.drag);
    if(times && times->last>0){
        char line[72];
        snprintf(line,sizeof line,"LAST  %.2f     BEST  %.2f",times->last,times->fastest);
        u.rounded({24,24,u.measure(line,20)+34,42},10,navy);
        u.text(line,{41,33},20,snow);
    }
    if(race.recovery.falling() || race.driveInput.handbrake){
        u.rounded({27,643,130,43},10,C(.73f,.08f,.14f,.9f));
        centerText(u,race.recovery.falling()?"RECOVER":"E-BRAKE",92,649,24,snow,bold);
    }
}
