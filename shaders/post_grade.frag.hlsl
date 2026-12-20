// Last step for the world picture: hot air trembles over rock, the wind drives thin veils of sand over the map, then
// the glow, color grading and darker corners. Outside the map black stays black.
// Register spaces: see scene_light.frag.hlsl

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    glowTexture : register(t1, space2);
SamplerState glowSampler : register(s1, space2);
Texture2D    groundTexture : register(t2, space2);      // one pixel per map tile: R = hot rock, G = how much sand flies here
SamplerState groundSampler : register(s2, space2);
Texture2D    noiseTexture : register(t3, space2);       // repeats: R, G = soft noise, B = fine noise
SamplerState noiseSampler : register(s3, space2);

cbuffer PostGrade : register(b0, space3) {
    float3 tint;            // color of the sunlight, 1 = unchanged
    float  glowStrength;
    float2 center;          // middle of the map view in texture coordinates
    float2 perHalfSize;     // 1 / half the size of the map view
    float  saturation;      // 1 = unchanged
    float  contrast;        // 0 = unchanged
    float  vignette;        // how much darker the corners are, 0 = unchanged
    float  unused;
    float2 firstTile;       // map position of the left upper corner of the picture, in tiles
    float2 tilesPerPicture;
    float2 perMapSize;      // 1 / size of the map in tiles
    float  veil;            // opacity of the veils, 0 = none
    float  heat;            // way of the trembling pixels in tiles, 0 = none
    float4 drift;           // how far the patterns have moved, 0..1: veils, second veils, grains, hot air
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

float4 main(PSInput input) : SV_Target0 {
    float2 tile = firstTile + input.v_uv * tilesPerPicture;
    float2 mapPosition = tile * perMapSize;
    float2 ground = groundTexture.Sample(groundSampler, mapPosition).rg * all(mapPosition == saturate(mapPosition));

    // hot air rises: the pattern moves up, and it trembles only in patches
    float patches = smoothstep(0.35, 0.65, noiseTexture.Sample(noiseSampler, tile * 0.07 + float2(0.0, drift.w)).g);
    float2 tremble = noiseTexture.Sample(noiseSampler, tile * float2(0.30, 0.55) + float2(0.0, frac(drift.w * 8.0))).rg - 0.5;
    float2 uv = input.v_uv + tremble * (heat * ground.r * patches) / tilesPerPicture;
    float4 scene = sceneTexture.Sample(sceneSampler, uv) * input.v_color;

    // veils are long in the direction of the wind, grains are fine streaks inside of them
    float2 wind = float2(dot(tile, float2(0.94, 0.34)), dot(tile, float2(-0.34, 0.94)));
    float cloud = 0.6 * noiseTexture.Sample(noiseSampler, wind * float2(0.040, 0.110) - float2(drift.x, 0.0)).r
                + 0.4 * noiseTexture.Sample(noiseSampler, wind * float2(0.090, 0.270) - float2(drift.y, 0.3)).g;
    float grains = noiseTexture.Sample(noiseSampler, wind * float2(0.120, 0.900) - float2(drift.z, 0.0)).b;
    float sand = saturate(veil * ground.g * smoothstep(0.45, 0.75, cloud) * (0.5 + 0.9 * grains));
    scene.rgb = lerp(scene.rgb, float3(0.96, 0.84, 0.65), sand);

    float3 glow = saturate(glowTexture.Sample(glowSampler, input.v_uv).rgb * glowStrength);
    float3 color = 1.0 - (1.0 - scene.rgb) * (1.0 - glow);      // never clips
    float brightness = dot(color, float3(0.299, 0.587, 0.114));
    color = saturate(lerp(brightness.xxx, color, saturation) * tint);
    color = lerp(color, color * color * (3.0 - 2.0 * color), contrast);
    float2 position = (input.v_uv - center) * perHalfSize;
    color *= 1.0 - vignette * smoothstep(0.6, 1.5, length(position));
    return float4(color, scene.a);
}
