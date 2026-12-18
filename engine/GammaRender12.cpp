// GRE builds the native frame directly, without the X-Ray raster bridge.
#define NOMINMAX
#include "GammaDevice12.inl"
namespace GammaLightR4 {
namespace code {
#include "GammaFrame12.bytecode.h"
}
void release(){publish({});}
}
#include "GammaFrame12.inl"
