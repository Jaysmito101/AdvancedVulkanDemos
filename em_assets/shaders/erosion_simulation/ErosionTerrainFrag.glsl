#version 450

#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 1) uniform sampler2D sampledImages[];

layout(push_constant) uniform TerrainSettings {
    mat4 viewProjectionMatrix;
    uint gridResolution;
    uint textureResolution;
    float terrainSize;
    float heightScale;
    uint heightmapDescriptorIndex;
} settings;

layout(location = 0) in vec2 inTerrainUv;
layout(location = 0) out vec4 outColor;

float sampleHeight(vec2 uv)
{
    float lastTexel = float(settings.textureResolution - 1u);
    vec2 samplePosition = clamp(uv, vec2(0.0), vec2(1.0)) * lastTexel;
    ivec2 base = ivec2(floor(samplePosition));
    ivec2 next = min(base + ivec2(1), ivec2(int(settings.textureResolution) - 1));
    vec2 blend = fract(samplePosition);
    float lower = mix(
        texelFetch(sampledImages[settings.heightmapDescriptorIndex], base, 0).r,
        texelFetch(sampledImages[settings.heightmapDescriptorIndex], ivec2(next.x, base.y), 0).r,
        blend.x);
    float upper = mix(
        texelFetch(sampledImages[settings.heightmapDescriptorIndex], ivec2(base.x, next.y), 0).r,
        texelFetch(sampledImages[settings.heightmapDescriptorIndex], next, 0).r,
        blend.x);
    return mix(lower, upper, blend.y);
}

void main()
{
    float height = sampleHeight(inTerrainUv);
    float texelStep = 1.0 / float(settings.textureResolution - 1u);
    float leftHeight = sampleHeight(inTerrainUv - vec2(texelStep, 0.0));
    float rightHeight = sampleHeight(inTerrainUv + vec2(texelStep, 0.0));
    float downHeight = sampleHeight(inTerrainUv - vec2(0.0, texelStep));
    float upHeight = sampleHeight(inTerrainUv + vec2(0.0, texelStep));

    float heightDerivativeScale = settings.heightScale * float(settings.textureResolution - 1u) / (2.0 * settings.terrainSize);
    vec3 normal = normalize(vec3(
        -(rightHeight - leftHeight) * heightDerivativeScale,
        1.0,
        -(upHeight - downHeight) * heightDerivativeScale));

    vec3 color = mix(
        vec3(0.075, 0.19, 0.17),
        vec3(0.24, 0.39, 0.23),
        smoothstep(0.10, 0.45, height));
    color = mix(color, vec3(0.48, 0.43, 0.32), smoothstep(0.48, 0.72, height));
    color = mix(color, vec3(0.78, 0.80, 0.75), smoothstep(0.77, 0.94, height));

    float slope = 1.0 - normal.y;
    color = mix(color, vec3(0.36, 0.37, 0.34), smoothstep(0.25, 0.55, slope) * 0.72);
    vec3 lightDirection = normalize(vec3(-0.45, 0.82, -0.38));
    float diffuse = max(dot(normal, lightDirection), 0.0);
    color *= 0.36 + diffuse * 0.76;

    outColor = vec4(color, 1.0);
}
