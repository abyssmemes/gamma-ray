#pragma once
#include <d3d11.h>
namespace GammaPostR4 {
struct Vec { float x,y,z,w; };
struct View {
    Vec right,up,forward,eye,grade;
    float delta,bounce,aim;
    unsigned frame;
    bool linearContact;
};
void render(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11RenderTargetView* back,
            ID3D11ShaderResourceView* positions, const View& camera);
ID3D11RenderTargetView* highlightTarget(ID3D11Device*,unsigned,unsigned,unsigned);
void markWeapon(ID3D11DeviceContext*,ID3D11DepthStencilView*,unsigned frame);
void release();
bool controlsDof();
unsigned skyFlags(unsigned* quality=nullptr);
void recordSky(unsigned state);
struct SkyOptions {
    float cloudShade, ripples, falloff;
    bool clouds, multiple;
};
SkyOptions environment();
}
