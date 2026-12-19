// Light pass with relief: like scene_light.frag.hlsl, but the light also has a direction. Walls that face an explosion
// become brighter, walls on the other side stay dark. Flat ground looks the same as with scene_light.

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    lightTexture : register(t1, space2);
SamplerState lightSampler : register(s1, space2);
Texture2D    directionTexture : register(t2, space2);   // light coming from the east, west, north and south; the sum is its brightness
SamplerState directionSampler : register(s2, space2);
Texture2D    normalTexture : register(t3, space2);      // rgb = normal * a, x = east, y = north, z = up; a = 0: flat ground
SamplerState normalSampler : register(s3, space2);

cbuffer SceneLight : register(b0, space3) {
    float3 ambient;         // color of the daylight, 1 = scene unchanged
    float  lightStrength;   // brightness of a white pixel in the light map
};

static const float RELIEF = 2.5;    // how much the direction of a surface matters

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target0 {
    float4 scene = sceneTexture.Sample(sceneSampler, input.v_uv) * input.v_color;
    float3 light = lightTexture.Sample(lightSampler, input.v_uv).rgb * lightStrength;

    float4 from = directionTexture.Sample(directionSampler, input.v_uv);
    float2 toLight = 2.0 * (from.xz - from.yw) / max(dot(from, 1.0), 0.004);
    float  sideways = min(dot(toLight, toLight), 1.0);
    float3 lightDirection = float3(toLight / max(length(toLight), 1.0), sqrt(1.0 - sideways));

    float4 surface = normalTexture.Sample(normalSampler, input.v_uv);
    float3 normal = surface.rgb * 2.0 - surface.a + float3(0.0, 0.0, 1.0 - surface.a);
    light *= max(0.0, 1.0 + RELIEF * (dot(normal, lightDirection) - lightDirection.z));

    float3 base = scene.rgb * ambient;
    // a weak light brightens like a multiplication, a strong one approaches white without reaching it
    float3 room = max(1.0 - base, 0.001);
    return float4(base + room * (1.0 - exp(-scene.rgb * light / room)), scene.a);
}
