#pragma once
// xrGame main thread. A network slot is a lookup key only for this session.
namespace GammaRegistry {
    void newGame();
    void bind(u16 slot);
    void release(u16 slot);
    u64 identity(u16 slot);
    u16 resolve(u64 id);
    bool use();
    void gateScript();
    void replayFrame();
    void testScripts(u16 zaton,u16 jupiter,u16 child);
    void capture(u16 slot,u16 parent,const char* section);
}
