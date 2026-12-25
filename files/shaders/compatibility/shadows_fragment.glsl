// Modified by ItsThatNova, 2026-12-24. See FORK-NOTES.md.
#define SHADOWS @shadows_enabled
#define SHADOW_FILTER_SIZE @shadowFilterSize

#if SHADOWS
    uniform float maximumShadowMapDistance;
    uniform float shadowFadeStart;
    @foreach shadow_texture_unit_index @shadow_texture_unit_list
        uniform sampler2DShadow shadowTexture@shadow_texture_unit_index;
        varying vec4 shadowSpaceCoords@shadow_texture_unit_index;

#if @perspectiveShadowMaps
        varying vec4 shadowRegionCoords@shadow_texture_unit_index;
#endif
    @endforeach

#if SHADOW_FILTER_SIZE > 1
// Percentage closer filtering with a tent shaped weight that reaches SHADOW_FILTER_SIZE texels in each direction.
// The hardware blends 2x2 texels in one lookup. Placing each lookup by the weights of its texels covers
// (2 * SHADOW_FILTER_SIZE)^2 texels with SHADOW_FILTER_SIZE^2 lookups, without noise.
float softShadow(sampler2DShadow shadowTexture, vec3 shadowXYZ)
{
    const float size = float(SHADOW_FILTER_SIZE);
    const float resolution = float(@shadowFilterResolution);
    vec2 position = shadowXYZ.xy * resolution - 0.5;
    vec2 texel = floor(position);
    vec2 fraction = position - texel;
    float light = 0.0;
    for (int y = 0; y < SHADOW_FILTER_SIZE; ++y)
    {
        for (int x = 0; x < SHADOW_FILTER_SIZE; ++x)
        {
            vec2 first = vec2(float(x), float(y)) * 2.0 - (size - 1.0);
            vec2 firstWeight = size - abs(first - fraction);
            vec2 secondWeight = size - abs(first + 1.0 - fraction);
            vec2 weight = firstWeight + secondWeight;
            vec2 uv = (texel + first + secondWeight / weight + 0.5) / resolution;
            light += weight.x * weight.y * shadow2D(shadowTexture, vec3(uv, shadowXYZ.z)).r;
        }
    }
    return light / (size * size * size * size);
}
#endif
#endif // SHADOWS

float unshadowedLightRatio(float distance)
{
    float shadowing = 1.0;
#if SHADOWS
#if @limitShadowMapDistance
    float fade = clamp((distance - shadowFadeStart) / (maximumShadowMapDistance - shadowFadeStart), 0.0, 1.0);
    if (fade == 1.0)
        return shadowing;
#endif
    bool doneShadows = false;
    @foreach shadow_texture_unit_index @shadow_texture_unit_list
        if (!doneShadows)
        {
            vec3 shadowXYZ = shadowSpaceCoords@shadow_texture_unit_index.xyz / shadowSpaceCoords@shadow_texture_unit_index.w;
#if @perspectiveShadowMaps
            vec3 shadowRegionXYZ = shadowRegionCoords@shadow_texture_unit_index.xyz / shadowRegionCoords@shadow_texture_unit_index.w;
#endif
            if (all(lessThan(shadowXYZ.xy, vec2(1.0, 1.0))) && all(greaterThan(shadowXYZ.xy, vec2(0.0, 0.0))))
            {
#if SHADOW_FILTER_SIZE > 1
                shadowing = min(softShadow(shadowTexture@shadow_texture_unit_index, shadowXYZ), shadowing);
#else
                shadowing = min(shadow2DProj(shadowTexture@shadow_texture_unit_index, shadowSpaceCoords@shadow_texture_unit_index).r, shadowing);
#endif

                doneShadows = all(lessThan(shadowXYZ, vec3(0.95, 0.95, 1.0))) && all(greaterThan(shadowXYZ, vec3(0.05, 0.05, 0.0)));
#if @perspectiveShadowMaps
                doneShadows = doneShadows && all(lessThan(shadowRegionXYZ, vec3(1.0, 1.0, 1.0))) && all(greaterThan(shadowRegionXYZ.xy, vec2(-1.0, -1.0)));
#endif
            }
        }
    @endforeach
#if @limitShadowMapDistance
    shadowing = mix(shadowing, 1.0, fade);
#endif
#endif // SHADOWS
    return shadowing;
}

void applyShadowDebugOverlay()
{
#if SHADOWS && @useShadowDebugOverlay
    bool doneOverlay = false;
    float colourIndex = 0.0;
    @foreach shadow_texture_unit_index @shadow_texture_unit_list
        if (!doneOverlay)
        {
            vec3 shadowXYZ = shadowSpaceCoords@shadow_texture_unit_index.xyz / shadowSpaceCoords@shadow_texture_unit_index.w;
#if @perspectiveShadowMaps
            vec3 shadowRegionXYZ = shadowRegionCoords@shadow_texture_unit_index.xyz / shadowRegionCoords@shadow_texture_unit_index.w;
#endif
            if (all(lessThan(shadowXYZ.xy, vec2(1.0, 1.0))) && all(greaterThan(shadowXYZ.xy, vec2(0.0, 0.0))))
            {
                colourIndex = mod(@shadow_texture_unit_index.0, 3.0);
                if (colourIndex < 1.0)
                    gl_FragData[0].x += 0.1;
                else if (colourIndex < 2.0)
                    gl_FragData[0].y += 0.1;
                else
                    gl_FragData[0].z += 0.1;

                doneOverlay = all(lessThan(shadowXYZ, vec3(0.95, 0.95, 1.0))) && all(greaterThan(shadowXYZ, vec3(0.05, 0.05, 0.0)));
#if @perspectiveShadowMaps
                doneOverlay = doneOverlay && all(lessThan(shadowRegionXYZ.xyz, vec3(1.0, 1.0, 1.0))) && all(greaterThan(shadowRegionXYZ.xy, vec2(-1.0, -1.0)));
#endif
            }
        }
    @endforeach
#endif // SHADOWS
}
