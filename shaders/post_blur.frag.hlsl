// Glow, step 2: blur in one direction (Gauss, 9 pixels with 5 samples), used for rows and columns in turn.
// Register spaces: see scene_light.frag.hlsl

Texture2D    glowTexture : register(t0, space2);
SamplerState glowSampler : register(s0, space2);

cbuffer PostBlur : register(b0, space3) {
    float2 pixelStep;       // one pixel in the direction of the blur in texture coordinates
    float2 unused;
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target0 {
    float2 near = pixelStep * 1.3846154;
    float2 far = pixelStep * 3.2307692;
    float3 sum = glowTexture.Sample(glowSampler, input.v_uv).rgb * 0.2270270;
    sum += (glowTexture.Sample(glowSampler, input.v_uv + near).rgb + glowTexture.Sample(glowSampler, input.v_uv - near).rgb) * 0.3162162;
    sum += (glowTexture.Sample(glowSampler, input.v_uv + far).rgb + glowTexture.Sample(glowSampler, input.v_uv - far).rgb) * 0.0702703;
    return float4(sum * input.v_color.rgb, 1.0);
}
