#pragma once
#include "../engine/GammaLogWindow.h"
#include <string>
#include <vector>
#include <cassert>

static void checkHistory(){
    struct Output {
        std::string data;
        size_t at=0;
        bool open=true,close=true;
        int allowance=100;
        bool begin(size_t offset){
            at=offset;
            return open&&at<=data.size();
        }
        bool write(const char* s,size_t n){
            if(!allowance--)return false;
            data.replace(at,n,s,n);
            at+=n;
            return true;
        }
        bool finish(){return close;}
    } sink;
    GammaLog::History history;
    GammaLog::Digest full;
    std::vector<std::string> rows{"first","","third","fourth"};
    const auto text=[](const std::string& s){return s.c_str();};
    const auto save=[&](size_t keep){return history.save(rows,keep,text,sink,full);};
    const std::string a="first\r\n\r\nthird\r\nfourth\r\n";
    assert(save(2)&&history.retired==2&&history.prefix.bytes==9&&rows.size()==2);
    assert(save(2)&&sink.data==a&&full.bytes==a.size());
    rows.push_back("fifth");
    rows.push_back("sixth");
    sink.open=false;
    assert(!save(2));
    sink.open=true;
    sink.allowance=5;
    assert(!save(2));
    sink.allowance=100;
    sink.close=false;
    assert(!save(2)&&history.retired==2&&rows.size()==4);
    sink.close=true;
    const auto b=a+"fifth\r\nsixth\r\n";
    assert(save(2)&&history.retired==4&&sink.data==b&&full.bytes==b.size());
    GammaLog::Digest expected;
    expected.add(b.data(),b.size());
    assert(full.hash==expected.hash);
    rows.push_back("last");
    assert(save(rows.size())&&history.retired==4&&sink.data==b+"last\r\n");
    sink.data.clear();
    assert(!save(1)&&rows.size()==3);
    std::puts("Console history, repeated flush and failed writes passed");
}
