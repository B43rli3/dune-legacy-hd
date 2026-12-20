// F2b fog: unexplored and fogged land is covered by thick, slowly moving dust clouds with light and shadow.
// The mask (t0) is the soft fog texture of SoftFog: red = brightness (unexplored land is darker), green = unexplored,
// blue = fogged (both 0..1, soft only on the open side). Unexplored texels stay fully covered: the clouds only change
// the color there, never the alpha. Only the soft border on the open side gets ragged wisps, so nothing is revealed
// that the classic fog hides. Fogged land keeps about the classic darkness, the clouds make it a bit uneven.
// Register spaces: see scene_light.frag.hlsl

Texture2D    maskTexture : register(t0, space2);
SamplerState maskSampler : register(s0, space2);
Texture2D    cloudTexture : register(t1, space2);       // repeats: tileable dusty cloud picture
SamplerState cloudSampler : register(s1, space2);

cbuffer Fog : register(b0, space3) {
    float2 firstTile;       // map position of the left upper corner of the mask, in tiles
    float2 tilesPerPicture; // size of the mask in tiles
    float4 drift;           // how far the two cloud layers have moved, in repeats of the cloud picture
    float4 warpDrift;       // the same for the slow swirls
    float  fogAlpha;        // coverage of fogged land, 0..1
    float3 unused;
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

// density of the cloud picture, 0..1 (its colors run from about 0.15 to 0.5 in brightness)
float density(float2 p) {
    float3 c = cloudTexture.Sample(cloudSampler, p).rgb;
    return saturate((dot(c, float3(0.299, 0.587, 0.114)) - 0.15) * 2.9);
}

float4 main(PSInput input) : SV_Target0 {
    float4 mask = maskTexture.Sample(maskSampler, input.v_uv);
    float unexplored = mask.g;
    float fogged = mask.b;
    if(max(unexplored, fogged) <= 0.002) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float brightness = mask.r;      // 1 = fogged, lower = unexplored

    float2 tile = firstTile + input.v_uv * tilesPerPicture;

    // slow swirls bend both layers, so the clouds roll instead of sliding like a picture
    float2 warp = float2(density(tile / 17.0 + warpDrift.xy), density(tile / 17.0 + warpDrift.zw + 0.37)) - 0.5;
    float2 p1 = tile / 13.0 + warp * 0.45 + drift.xy;
    float2 p2 = tile / 5.5 + warp * 0.30 + drift.zw;
    float big = density(p1);
    float small = density(p2);
    float cloud = saturate(0.62 * big + 0.38 * small);

    // relief: light from the upper left on the slopes of the big clouds
    const float e = 0.035;
    float slopeX = density(p1 + float2(e, 0.0)) - density(p1 - float2(e, 0.0));
    float slopeY = density(p1 + float2(0.0, e)) - density(p1 - float2(0.0, e));
    float lit = saturate(0.5 - (slopeX + slopeY) * 1.6);

    // dusty colors: deep brown in the valleys, warm grey on the tops, a brighter rim where the light falls
    float3 low = float3(0.11, 0.095, 0.08);
    float3 mid = float3(0.27, 0.235, 0.19);
    float3 high = float3(0.46, 0.40, 0.32);
    float3 color = lerp(low, mid, smoothstep(0.0, 0.8, cloud));
    color = lerp(color, high, smoothstep(0.45, 1.0, cloud) * (0.35 + 0.65 * lit));
    color *= 0.8 + 0.4 * lit;
    color *= lerp(0.55, 1.0, brightness);

    // ragged border: only where the mask is soft (0 < unexplored < 1), fully covered texels keep their coverage
    float border = 4.0 * unexplored * (1.0 - unexplored);
    float coverage = saturate(unexplored + (small - 0.45) * 1.1 * border);
    coverage = max(coverage, saturate(fogged * fogAlpha * (0.82 + 0.36 * cloud)));
    return float4(color, coverage * input.v_color.a);
}
