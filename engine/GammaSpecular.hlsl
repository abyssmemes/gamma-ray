float3 gammaFresnel(float3 f0,float cosTheta){
    return f0+(1-f0)*pow(1-saturate(cosTheta),5);
}
float gammaGGX(float nh,float nl,float nv,float a2){
    float den=nh*nh*(a2-1)+1;
    float distribution=a2/max(1e-10,3.14159265*den*den);
    float visibility=.5/max(.00001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    return distribution*visibility;
}
