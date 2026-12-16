#pragma once
namespace GammaAccess {
struct Status {
    unsigned closed,changes,waited,waiting,tick,travelMm;
    bool delivered,nearby;
};
ENGINE_API bool query(Status& result);
ENGINE_API bool setOpen(unsigned link,bool open);
}
