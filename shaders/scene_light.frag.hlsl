// Light pass: the finished scene is multiplied by the ambient light, then the light map (explosions, muzzle flashes,
// lamps) is added softly, so bright places never clip. With ambient = 1 and no light a pixel stays exactly the same.
//
// Fragment shader for SDL's "gpu" renderer (SDL_CreateGPURenderState). The register spaces follow the SDL_GPU rules:
// textures and samplers in space2, uniforms in space3.

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    lightTexture : register(t1, space2);
SamplerState lightSampler : register(s1, space2);

cbuffer SceneLight : register(b0, space3) {
    float3 ambient;         // color of the daylight, 1 = scene unchanged
    float  lightStrength;   // brightness of a white pixel in the light map
};

// SDL's compiled vertex shader numbers its outputs TEXCOORD0, TEXCOORD1, ...; Direct3D 12 matches them by name
struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target0 {
    float4 scene = sceneTexture.Sample(sceneSampler, input.v_uv) * input.v_color;
    float3 light = lightTexture.Sample(lightSampler, input.v_uv).rgb * lightStrength;
    float3 base = scene.rgb * ambient;
    // a weak light brightens like a multiplication, a strong one approaches white without reaching it
    float3 room = max(1.0 - base, 0.001);
    return float4(base + room * (1.0 - exp(-scene.rgb * light / room)), scene.a);
}
