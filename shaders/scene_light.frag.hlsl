// Light pass: the finished scene is multiplied by ambient light plus a light map (point lights of explosions,
// muzzle flashes, lamps), then bright values are rolled off softly instead of being clipped.
//
// Fragment shader for SDL's "gpu" renderer (SDL_CreateGPURenderState). Inputs match SDL's own vertex shader,
// the register spaces follow the SDL_GPU rules: textures and samplers in space2, uniforms in space3.

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    lightTexture : register(t1, space2);
SamplerState lightSampler : register(s1, space2);

cbuffer SceneLight : register(b0, space3) {
    float3 ambient;         // color of the daylight, 1 = scene unchanged
    float  lightStrength;   // 0 = light map ignored
    float  shoulder;        // brightness where the roll-off starts, 1 = plain clipping
    float3 unused;
};

// SDL's compiled vertex shader numbers its outputs TEXCOORD0, TEXCOORD1, ...; Direct3D 12 matches them by name
struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float3 rollOff(float3 c) {
    // identity below the shoulder, then approaches 1 without ever reaching it
    float range = max(1.0 - shoulder, 1e-4);
    float3 over = max(c - shoulder, 0.0);
    return min(c, shoulder) + range * over / (over + range);
}

float4 main(PSInput input) : SV_Target0 {
    float4 scene = sceneTexture.Sample(sceneSampler, input.v_uv) * input.v_color;
    float3 light = ambient + lightTexture.Sample(lightSampler, input.v_uv).rgb * lightStrength;
    return float4(rollOff(scene.rgb * light), scene.a);
}
