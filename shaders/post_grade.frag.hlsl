// Last step for the world picture: shock waves of big explosions bend the picture, hot air trembles over rock, spice
// glitters, sandworms push ridges of sand, sonic waves ripple the air, the wind drives thin veils of sand over the map (thick clouds of dust in a sand storm), then the glow,
// color grading and darker corners. Outside the map black stays black.
// Register spaces: see scene_light.frag.hlsl

Texture2D    sceneTexture : register(t0, space2);
SamplerState sceneSampler : register(s0, space2);
Texture2D    glowTexture : register(t1, space2);
SamplerState glowSampler : register(s1, space2);
Texture2D    groundTexture : register(t2, space2);      // one pixel per map tile: R = hot rock, G = how much sand flies here, B = spice, A = 1 - spice bloom
SamplerState groundSampler : register(s2, space2);
Texture2D    noiseTexture : register(t3, space2);       // repeats: R, G = soft noise, B = fine noise
SamplerState noiseSampler : register(s3, space2);

#define MAX_WAVES 8
#define MAX_HEAT 8
#define MAX_DEVILS 4
#define MAX_EMBERS 12
#define MAX_WORM 16
#define MAX_SONIC 4

cbuffer PostGrade : register(b0, space3) {
    float3 tint;            // color of the sunlight, 1 = unchanged
    float  glowStrength;
    float2 center;          // middle of the map view in texture coordinates
    float2 perHalfSize;     // 1 / half the size of the map view
    float  saturation;      // 1 = unchanged
    float  contrast;        // 0 = unchanged
    float  vignette;        // how much darker the corners are, 0 = unchanged
    float  wormSand;        // how much the ground moves where a sandworm burrows, 0 = not at all
    float2 firstTile;       // map position of the left upper corner of the picture, in tiles
    float2 tilesPerPicture;
    float2 perMapSize;      // 1 / size of the map in tiles
    float  veil;            // opacity of the veils, 0 = none
    float  heat;            // way of the trembling pixels in tiles, 0 = none
    float4 drift;           // how far the patterns have moved, 0..1: veils, second veils, grains, hot air
    float  glitter;         // brightness of the sparks on spice, 0 = none
    float  glitterTime;     // seconds, repeats after 1024
    float  storm;           // sand storm, 0 = none, 1 = strongest
    float  waveCount;       // number of shock waves in use
    float4 waves[MAX_WAVES];   // shock waves: center in tiles, radius in tiles, strength (way of the pixels in tiles)
    float  heatCount;       // number of hot spots in use
    float  devilCount;      // number of dust devils in use
    float  fireHeat;        // way of the trembling pixels above fire, in tiles
    float  devilTime;       // seconds, repeats after 1024
    float4 heatSpots[MAX_HEAT];     // fires and explosions: center in tiles, radius in tiles, strength 0..1
    float4 devils[MAX_DEVILS];      // small whirls of sand: center in tiles, radius in tiles, strength 0..1
    float  emberCount;      // number of glowing embers in use
    float  emberGlow;       // brightness of embers, 0 = none
    float  bloomGlow;       // brightness of the light of spice blooms, 0 = none
    float  wormCount;       // number of points of sandworm tracks in use
    float4 embers[MAX_EMBERS];      // glowing embers after explosions: center in tiles, radius in tiles, strength 0..1
    float4 worm[MAX_WORM];          // tracks of burrowing sandworms: center in tiles, radius in tiles, strength 0..1 (1 = the worm is here now)
    float  sonicCount;      // number of sonic waves in use
    float3 unused3;
    float4 sonic[MAX_SONIC];        // waves of sonic tanks: front in tiles, direction (length = strength)
};

struct PSInput {
    float4 v_color : TEXCOORD0;
    float2 v_uv : TEXCOORD1;
};

// random numbers 0..1 for a cell of a grid
float3 hash3(float2 cell) {
    float3 p = frac(float3(cell.xyx) * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.xxy + p.yzz) * p.zyx);
}

float4 main(PSInput input) : SV_Target0 {
    float2 tile = firstTile + input.v_uv * tilesPerPicture;
    float2 mapPosition = tile * perMapSize;
    bool onMap = all(mapPosition == saturate(mapPosition));
    float4 groundHere = groundTexture.Sample(groundSampler, mapPosition);
    float3 ground = groundHere.rgb * onMap;
    float bloom = (1.0 - groundHere.a) * onMap;

    // a shock wave is a ring that runs outwards and pushes the picture away from the center; it is brighter where it pushes
    float2 push = 0.0;
    float flash = 0.0;
    int count = min((int)waveCount, MAX_WAVES);
    for(int i = 0; i < count; i++) {        // usually no wave at all: the loop ends at once
        float2 away = tile - waves[i].xy;
        float distance = length(away);
        float ring = (distance - waves[i].z) * 4.0;      // the ring is half a tile wide
        float bell = exp(-ring * ring);
        push += away / max(distance, 0.001) * (bell * ring * -1.6 * waves[i].w);   // pixels in front come from inside, behind from outside
        flash += bell * waves[i].w;
    }

    // hot air rises: the pattern moves up, and it trembles only in patches
    float patches = smoothstep(0.35, 0.65, noiseTexture.Sample(noiseSampler, tile * 0.07 + float2(0.0, drift.w)).g);
    float2 tremble = noiseTexture.Sample(noiseSampler, tile * float2(0.30, 0.55) + float2(0.0, frac(drift.w * 8.0))).rg - 0.5;
    float2 shift = tremble * (heat * ground.r * patches);

    // above fire and explosions the air trembles faster and finer; the hot zone reaches up more than down
    int heatSpotCount = min((int)heatCount, MAX_HEAT);
    if(heatSpotCount > 0) {
        float hot = 0.0;
        for(int i = 0; i < heatSpotCount; i++) {
            float2 away = (tile - heatSpots[i].xy + float2(0.0, 0.45 * heatSpots[i].z)) / heatSpots[i].z;
            away.y /= (away.y < 0.0) ? 1.7 : 1.0;
            float inside = saturate(1.0 - length(away));
            hot = max(hot, inside * inside * heatSpots[i].w);
        }
        float2 flicker = noiseTexture.Sample(noiseSampler, tile * float2(1.1, 1.8) + float2(0.0, frac(drift.w * 40.0))).rg - 0.5;
        shift += flicker * fireHeat * hot;
    }

    // a dust devil turns the ground below it a little
    int devilsInUse = min((int)devilCount, MAX_DEVILS);
    for(int i = 0; i < devilsInUse; i++) {
        float2 away = tile - devils[i].xy;
        float part = saturate(1.0 - length(away) / devils[i].z);
        float angle = 1.8 * part * part * devils[i].w;
        float2 turned = float2(away.x * cos(angle) - away.y * sin(angle), away.x * sin(angle) + away.y * cos(angle));
        shift += turned - away;
    }
    // a sandworm pushes a ridge of sand ahead of it under the surface; behind it the sand sinks back, rough and darker
    float2 slope = 0.0;
    float rough = 0.0;
    int wormPoints = min((int)wormCount, MAX_WORM);
    for(int w = 0; w < wormPoints; w++) {
        float2 away = (tile - worm[w].xy) / worm[w].z;
        float q = dot(away, away);
        if(q < 4.0) {
            float bell = exp(-3.0 * q);
            float height = worm[w].w * worm[w].w;      // the ridge sinks faster than the sand calms down
            slope += away * (bell * height);
            rough = max(rough, bell * worm[w].w);
        }
    }
    // the wave of a sonic tank pushes the air: ripples run ahead in its direction, behind it a widening wake
    float pressure = 0.0;
    int sonicInUse = min((int)sonicCount, MAX_SONIC);
    for(int n = 0; n < sonicInUse; n++) {
        float power = length(sonic[n].zw);
        float2 heading = sonic[n].zw / max(power, 0.0001);
        float2 away = tile - sonic[n].xy;
        float along = dot(away, heading);            // ahead > 0, behind < 0
        float across = dot(away, float2(-heading.y, heading.x));
        float width = 0.35 + 0.3 * saturate(-along / 3.0);
        float envelope = exp(-across * across / (width * width)) * ((along > 0.0) ? exp(-along * along * 8.0) : exp(along * 0.7));
        if(envelope > 0.002) {
            float ripple = sin(along * 9.0 - devilTime * 40.0) * envelope * power;
            shift += heading * (ripple * 0.08);
            pressure += ripple;
        }
    }
    slope *= wormSand;
    rough *= wormSand;
    shift -= slope * 0.10;      // the ridge bulges: the picture moves outwards from it
    float2 uv = input.v_uv + (shift - push) / tilesPerPicture;
    float4 scene = sceneTexture.Sample(sceneSampler, uv) * input.v_color;
    scene.rgb += saturate(flash * 8.0) * 0.12 * onMap;
    scene.rgb *= 1.0 + 0.06 * clamp(pressure, -1.0, 1.0);        // the crests of a sonic wave catch a little light
    if(rough > 0.0) {
        // the sun is in the north-west: that side of the ridge is bright, the other side in shadow
        float light = clamp(dot(slope, float2(-0.6, -0.8)), -0.5, 0.5);
        float clumps = noiseTexture.Sample(noiseSampler, tile * 3.5).b;      // the moved sand lies in small clumps
        scene.rgb *= (1.0 + ((light > 0.0) ? 1.1 : 1.5) * light) *      // the shadow is deeper than the light is bright
                     (1.0 - 0.10 * rough) * (1.0 + 0.45 * rough * (clumps - 0.55));
    }

    float pixelSize = fwidth(tile.y);       // in tiles
    // spice glitters in the sun: a few cells of a fine grid flash for a moment, each at its own time
    float2 grid = tile * 3.0;
    float2 cell = floor(grid);
    float spice = groundTexture.SampleLevel(groundSampler, (cell + 0.5) / 3.0 * perMapSize, 0.0).b * onMap;
    if((spice > 0.0) && (glitter > 0.0)) {     // most pixels have no spice
        float3 random = hash3(cell);
        float3 more = hash3(cell + 71.0);
        float2 spot = (frac(grid) - (0.2 + 0.6 * random.xy)) / 3.0;        // in tiles
        float life = frac(glitterTime * (0.18 + 0.12 * more.x) + random.z);
        float blink = smoothstep(0.0, 0.05, life) * (1.0 - smoothstep(0.05, 0.16, life)) * (more.y < 0.55 * spice);
        float size = max(0.03, 1.5 * pixelSize);                // a part of the tile, but never smaller than a pixel and a half
        float2 a = abs(spot) / size;
        float star = exp(-dot(a, a) * 0.5) + 0.5 * exp(-a.x * 0.7 - a.y * a.y * 0.8) + 0.5 * exp(-a.y * 0.7 - a.x * a.x * 0.8);
        scene.rgb += float3(1.0, 0.86, 0.62) * saturate(star * blink * glitter);
    }

    // spice blooms breathe a warm light before they burst
    if((bloomGlow > 0.0) && (bloom > 0.0)) {
        float pulse = bloomGlow * smoothstep(0.0, 1.0, bloom) * (0.6 + 0.4 * sin(6.2831853 * frac(glitterTime * 0.4)));
        scene.rgb += scene.rgb * float3(0.50, 0.26, 0.04) * pulse + float3(0.08, 0.035, 0.0) * pulse;
    }

    // where something was destroyed, embers glow in cracks and flicker; they also light what is next to them
    int embersInUse = min((int)emberCount, MAX_EMBERS);
    if(emberGlow > 0.0) {
        for(int e = 0; e < embersInUse; e++) {
            float distance = length(tile - embers[e].xy) / embers[e].z;
            if(distance < 2.0) {
                float flicker = 0.7 + 0.6 * noiseTexture.SampleLevel(noiseSampler, float2(frac(devilTime * 0.7), 0.37 * e + 0.11), 0.0).r;
                float strength = embers[e].w * emberGlow * flicker;
                float inside = saturate(1.0 - distance);
                float cracks = smoothstep(0.55, 0.7, noiseTexture.SampleLevel(noiseSampler, tile * 0.2 + 0.13 * e, 0.0).b);
                float near = saturate(1.0 - 0.5 * distance);
                scene.rgb *= 1.0 - 0.5 * smoothstep(0.0, 0.6, inside) * embers[e].w * emberGlow;       // scorched ground
                scene.rgb += scene.rgb * float3(0.40, 0.12, 0.02) * (near * near * strength);
                scene.rgb += float3(1.0, 0.30, 0.05) * (pow(inside, 1.2) * (0.08 + 1.1 * cracks) * strength * 0.75);
            }
        }
    }

    // veils are long in the direction of the wind, grains are fine streaks inside of them; a storm also covers rock
    float2 wind = float2(dot(tile, float2(0.94, 0.34)), dot(tile, float2(-0.34, 0.94)));
    float cloud = 0.6 * noiseTexture.Sample(noiseSampler, wind * float2(0.040, 0.110) - float2(drift.x, 0.0)).r
                + 0.4 * noiseTexture.Sample(noiseSampler, wind * float2(0.090, 0.270) - float2(drift.y, 0.3)).g;
    float grains = noiseTexture.Sample(noiseSampler, wind * float2(0.120, 0.900) - float2(drift.z, 0.0)).b;
    float flying = lerp(ground.g, max(ground.g, 0.6), storm) * onMap;      // thinner over rock: infantry stays visible
    float sand = saturate((veil + 0.28 * storm) * flying * smoothstep(0.45 - 0.15 * storm, 0.75, cloud) * (0.5 + 0.9 * grains));
    sand = min(sand, lerp(1.0, 0.62 * flying, storm));      // in a storm the thickest veils let a third of the picture through, over rock two thirds: house colors and infantry stay visible
    scene.rgb = lerp(scene.rgb, float3(0.96, 0.84, 0.65), sand);
    // dust devils: a spiral of sand that turns and is thickest in the middle
    for(int k = 0; k < devilsInUse; k++) {
        // the sun is in the north-west: the column of sand throws a soft shadow to the south-east
        float2 shade = (tile - devils[k].xy - float2(0.35, 0.3) * devils[k].z) / (0.8 * devils[k].z);
        scene.rgb *= 1.0 - 0.22 * devils[k].w * saturate(1.0 - dot(shade, shade));

        float2 away = tile - devils[k].xy;
        float distance = length(away) / devils[k].z;
        if(distance < 1.0) {
            float around = atan2(away.y, away.x) / 6.2831853;
            float spiral = noiseTexture.Sample(noiseSampler, float2(2.0 * around + 1.4 * distance - frac(devilTime * 0.9), distance * 0.35)).r;
            float body = pow(1.0 - distance, 1.2) * devils[k].w * smoothstep(0.25, 0.75, spiral);
            scene.rgb = lerp(scene.rgb, float3(1.0, 0.91, 0.74), saturate(0.85 * body));
        }
    }

    // dust in the air darkens the sun and turns everything ochre, in moving patches, but units stay easy to see
    float dust = storm * (0.55 + 0.45 * cloud) * onMap;
    scene.rgb = lerp(scene.rgb, scene.rgb * float3(0.86, 0.72, 0.56) + float3(0.10, 0.06, 0.02), dust);

    float3 glow = saturate(glowTexture.Sample(glowSampler, input.v_uv).rgb * glowStrength);
    float3 color = 1.0 - (1.0 - scene.rgb) * (1.0 - glow);      // never clips
    float brightness = dot(color, float3(0.299, 0.587, 0.114));
    color = saturate(lerp(brightness.xxx, color, saturation) * tint);
    color = lerp(color, color * color * (3.0 - 2.0 * color), contrast);
    float2 position = (input.v_uv - center) * perHalfSize;
    color *= 1.0 - vignette * smoothstep(0.6, 1.5, length(position));
    return float4(color, scene.a);
}
