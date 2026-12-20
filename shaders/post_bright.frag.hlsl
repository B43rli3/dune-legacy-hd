// Glow, step 1: shrinks the scene and keeps only what is brighter than sand in the sun (fire, shots, lamps).
// Register spaces: see scene_light.frag.hlsl

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);

cbuffer PostBright : register(b0, space3) {
    float2 tap;             // distance of the four samples from the center in texture coordinates
    float  threshold;       // brightness where the glow begins
    float  unused;
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float3 brightPart(float2 uv) {
    float3 color = sceneTexture.Sample(sceneSampler, uv).rgb;
    float brightness = dot(color, float3(0.299, 0.587, 0.114));
    return color * saturate((brightness - threshold) / (1.0 - threshold));
}

float4 main(PSInput input) : SV_Target0 {
    float3 sum = brightPart(input.v_uv + tap) + brightPart(input.v_uv - tap)
               + brightPart(input.v_uv + float2(tap.x, -tap.y)) + brightPart(input.v_uv + float2(-tap.x, tap.y));
    return float4(sum * 0.25 * input.v_color.rgb, 1.0);
}
