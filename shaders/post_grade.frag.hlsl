// Last step for the world picture: adds the glow, then color grading and darker corners. Black stays black.
// Register spaces: see scene_light.frag.hlsl

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    glowTexture : register(t1, space2);
SamplerState glowSampler : register(s1, space2);

cbuffer PostGrade : register(b0, space3) {
    float3 tint;            // color of the sunlight, 1 = unchanged
    float  glowStrength;
    float2 center;          // middle of the map view in texture coordinates
    float2 perHalfSize;     // 1 / half the size of the map view
    float  saturation;      // 1 = unchanged
    float  contrast;        // 0 = unchanged
    float  vignette;        // how much darker the corners are, 0 = unchanged
    float  unused;
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target0 {
    float4 scene = sceneTexture.Sample(sceneSampler, input.v_uv) * input.v_color;
    float3 glow = saturate(glowTexture.Sample(glowSampler, input.v_uv).rgb * glowStrength);
    float3 color = 1.0 - (1.0 - scene.rgb) * (1.0 - glow);      // never clips
    float brightness = dot(color, float3(0.299, 0.587, 0.114));
    color = saturate(lerp(brightness.xxx, color, saturation) * tint);
    color = lerp(color, color * color * (3.0 - 2.0 * color), contrast);
    float2 position = (input.v_uv - center) * perHalfSize;
    color *= 1.0 - vignette * smoothstep(0.6, 1.5, length(position));
    return float4(color, scene.a);
}
