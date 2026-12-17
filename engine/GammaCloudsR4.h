#pragma once
#include <d3d11.h>
namespace GammaCloudsR4 {
struct Input {
    float x,z,y,time;
    float sunX,sunY,sunZ,cover;
    float wx,wz;
};
struct Output {
    ID3D11ShaderResourceView* dome;
    ID3D11ShaderResourceView* shadow;
    unsigned updates;
};
// Views are owned by the render thread until release or device replacement.
Output update(ID3D11Device* device,ID3D11DeviceContext* context,const Input& input)noexcept;
void release()noexcept;
}
