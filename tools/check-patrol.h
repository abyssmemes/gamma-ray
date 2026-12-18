#pragma once
#include "GammaDistrict.h"
#include "GammaPatrolRules.h"
#include <sstream>
#include <cassert>
#include <cstdio>
static void checkPatrolRules(){
 GammaRules::Program rules;
 auto readRules=[&](const char* s){std::istringstream input(s);return rules.read(input);};
 assert(readRules("GRBP1 2 patrol_speed a -1000 0 -40000 1000 4000 -20000 130 patrol_speed b 0 0 -40000 3000 4000 -20000 60 end"));
 assert(rules.speed(-1,0,-40)==130 && rules.speed(0,1,-30)==60);
 assert(rules.speed(1,0,-20)==100 && rules.speed(0,4,-30)==100);
 const auto valid=rules.revision;
 assert(!readRules("GRBP1 1 patrol_speed a 0 0 0 1 2 3 0 end"));
 assert(!readRules("GRBP1 1 patrol_speed a 0 0 0 0 2 3 50 end"));
 assert(!readRules("GRBP1 2 patrol_speed a 0 0 0 1 2 3 80 patrol_speed a 0 0 0 1 2 3 10 end"));
 assert(!readRules("GRBP1 65 end")&&!readRules("GRBP1 0 end extra")&&!readRules("GRBP1 0"));
 assert(rules.revision==valid && rules.speed(0,1,-30)==60);
 assert(readRules("GRBP1 0 end") && rules.speed(0,1,-30)==100);
 using Crowd=GammaDistrict::Population;
 Crowd patrol;
 assert(patrol.begin(7^valid,91000,20000,68000));
 Crowd::Rates rates;rates.fill(100);rates[0]=60;
 auto old=patrol.phase;
 patrol.advance(1000,0,0,&rates);
 assert(patrol.phase[0]-old[0]==570000 && patrol.phase[1]-old[1]==1087000);
 Crowd different;assert(different.begin(7,91000,20000,68000));
 assert(!different.restore(patrol.encode()));
 patrol.advance(500000,2,3,&rates);
 for(auto at:patrol.phase)assert(at==20000000||at==68000000||at==114000000||at==162000000);
 puts("Godot GRBP1 bounds, precedence, revision and patrol rates OK");
}
