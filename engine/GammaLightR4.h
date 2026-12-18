#pragma once
#include "GammaPostR4.h"
namespace GammaLightR4 {
ID3D11ShaderResourceView* waterView();
ID3D11ShaderResourceView* compute(ID3D11Device*,ID3D11DeviceContext*,ID3D11ShaderResourceView*,
    ID3D11ShaderResourceView*,const Params&,Geometry);
}
