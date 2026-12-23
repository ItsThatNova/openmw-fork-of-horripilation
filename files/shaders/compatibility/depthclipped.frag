#version 120
// Modified by ItsThatNova, 2026-12-23. See FORK-NOTES.md.

uniform sampler2D diffuseMap;

varying vec2 diffuseMapUV;
varying float alphaPassthrough;

#if @writeNormals
varying vec3 passViewNormal;
#endif

void main()
{
    float alpha = texture2D(diffuseMap, diffuseMapUV).a * alphaPassthrough;

    const float alphaRef = 0.499;

    if (alpha < alphaRef)
        discard;

#if @writeNormals
    // Models without normals face the camera.
    vec3 normal = dot(passViewNormal, passViewNormal) > 0.0 ? normalize(passViewNormal) : vec3(0.0, 0.0, 1.0);

    // The only color attachment is the normal buffer.
    gl_FragData[0] = vec4(normal * 0.5 + 0.5, 1.0);
#else
    // DO NOT write to color!
    // This is in charge of only updating depth buffer.
#endif
}
