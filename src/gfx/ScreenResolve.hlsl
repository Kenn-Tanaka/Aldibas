// SDR output only. Quantize the composed 16-bit frame in destination pixels.
Texture2D<float4> frame : register(t0);
float4 vertex(uint id : SV_VertexID) : SV_Position {
    return float4(id==2?3:-1,id==1?3:-1,0,1);
}
float4 pixel(float4 position : SV_Position) : SV_Target {
    uint2 p=uint2(position.xy);
    uint rank=0;
    [unroll] for(uint bit=0;bit<3;++bit) {
        uint x=(p.x>>bit)&1,y=(p.y>>bit)&1;
        rank+=((2*(x^y))+y)<<(2*(2-bit));
    }
    uint3 value=uint3(round(saturate(frame.Load(int3(p,0)).rgb)*65535));
    uint3 q=(value*32640+(2*rank+1)*65535)/8388480;
    return float4(float3(q)/255,1);
}
