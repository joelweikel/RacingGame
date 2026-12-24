#pragma once

#include "local_garage.hpp"
#include "local_session.hpp"
#include <string>

inline bool runLocalSessionTests(const CarAsset& asset, std::string& error)
{
    const auto check = [&](bool condition, const char* message) {
        if (!condition) error = message;
        return condition;
    };
    const float dt = 1.f / 120.f;
    LocalGarage garage;
    garage.begin({CarModel::Gale, CarModel::SlimRider});
    garage.update(0, 1, 0, false, false, dt);
    garage.update(1, 0, 1, false, false, dt);
    garage.update(1,-1, 0, false, false, dt);
    garage.update(0, 0,-1, false, false, dt);
    garage.update(0, 0, 0, true, false, dt);
    garage.update(0,-1, 0, false, false, dt);
    if (!check(garage.players[0].model == garage.players[1].model &&
               garage.players[0].setup.paint.r == 24 && garage.players[1].setup.paint.r == 254 &&
               garage.players[0].ready && !garage.complete(), "Independent local garage or ready lock failed")) return false;
    garage.update(1, 0,-1, false, false, dt);
    garage.update(1, 1, 0, false, false, dt);
    garage.update(1,-1, 0, false, false, dt);
    garage.update(1, 0,-1, false, false, dt);
    garage.update(1, 0, 0, true, false, dt);
    if (!check(garage.complete() && garage.players[1].setup.paint.r == 254,
               "Changing models lost a driver's setup or ready state")) return false;
    garage.update(1, 0, 0, false, true, dt);
    if (!check(!garage.complete() && garage.players[0].ready,
               "Backing out of ready unlocked the other player")) return false;

    const std::array<const CarAsset*,2> cars{&asset,&asset};
    LocalSession session;
    const DriveInput stage{1,0,false,false,false,true}, gas{1};
    session.reset(garage.setups());
    session.step({stage,gas},cars,dt);
    if (!check(!session.signal() && session.players[0].launchStaged && session.players[1].position.x == 0,
               "Both drivers must stage before countdown")) return false;
    session.step({stage,stage},cars,dt);
    session.step({gas,stage},cars,dt);
    if (!check(session.signal()==1 && session.lanes[0].phase==DragRace::Phase::Fouled,
               "False start advanced the other lane's tree")) return false;
    session.step({gas,gas},cars,dt);
    if (!check(session.winner()==3 && session.signal()==5, "Double foul was not recorded")) return false;
    for (int delay : {0,24}) {
        session.reset(garage.setups());
        if (!check(session.signal()==0 && session.winner()==-1 && session.players[0].position.z==-4 &&
                   session.players[1].position.z==4, "Local race reset failed")) return false;
        for (int i=0;i<180;++i) session.step({stage,stage},cars,dt);
        if (!check(session.signal()==4, "Shared tree failed to turn green")) return false;
        for (int i=0;i<4800 && session.lanes[0].phase!=DragRace::Phase::Finished;++i) {
            session.step({i<delay ? stage : gas,gas},cars,dt);
            if (!check(session.lanes[0].done() || session.winner()<0,"Results opened before second finish")) return false;
        }
        if (!check(session.winner()==(delay?1:2) && session.lanes[1].phase==DragRace::Phase::Finished &&
                   session.lanes[0].phase==DragRace::Phase::Finished, "Finish order or trailing lane time failed")) return false;
    }
    const auto finish=session.lanes[0];
    if (!check(finish.eighthMile>0 && finish.eighthMile<finish.elapsedTime &&
               (finish.trapMph<60 || (finish.zeroToSixty>0 && finish.zeroToSixty<finish.elapsedTime)),
               "Missing acceleration or eighth-mile time")) return false;
    const DriveInput steer{1,1};
    for (int i=0;i<1800;++i) session.step({steer,gas},cars,dt);
    if (!check(glm::length(session.players[0].velocity)==0 && glm::length(session.players[1].velocity)==0 &&
               session.players[0].position.x<808 && std::abs(session.players[0].steering)<.01f &&
               session.lanes[0].trapMph==finish.trapMph && session.lanes[0].total()==finish.total(),
               "Runoff braking or frozen finish stats failed")) return false;

    session.reset(garage.setups());
    session.treeStarted=true;
    for (auto& lane : session.lanes) lane.phase=DragRace::Phase::Racing;
    session.players[0].position={50,0,-.6f};
    session.players[1].position={50,0,.6f};
    session.players[0].velocity={20,0,5};
    session.players[1].velocity={20,0,-5};
    session.step({gas,gas},cars,dt);
    if (!check(session.players[0].velocity.z<0 && session.players[1].velocity.z>0 &&
               session.players[1].position.z-session.players[0].position.z>1.3f,
               "Drag car contact did not separate the cars")) return false;
    session.players[0].position={80,0,2};
    session.step({gas,gas},cars,dt);
    if (!check(!session.lanes[0].done() && session.players[0].position.z>1.5f,
               "Multiplayer centerline blocked or fouled a driver")) return false;
    session.raceElapsed=61.5f;
    session.step({gas,gas},cars,dt);
    if (!check(session.winner()==3 && session.lanes[0].timedOut, "Unfinished race did not time out")) return false;
    return true;
}
