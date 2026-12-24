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
        for (int i=0;i<4800 && session.lanes[0].phase!=DragRace::Phase::Finished;++i)
            session.step({i<delay ? stage : gas,gas},cars,dt);
        if (!check(session.winner()==(delay?1:2) && session.lanes[1].phase==DragRace::Phase::Finished &&
                   session.lanes[0].phase==DragRace::Phase::Finished, "Finish order or trailing lane time failed")) return false;
    }
    return true;
}
