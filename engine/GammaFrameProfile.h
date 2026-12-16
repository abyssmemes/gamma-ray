#pragma once
namespace GammaThreadTrace {
ENGINE_API long long beginSection();
ENGINE_API void section(const char* label,long long start);
ENGINE_API void luaSample(int before,int after,int step,int cycle,long long start);
}
