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

layout(location = 0) out vec2 outTerrainUv;

const vec2 triangleCorners[6] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 1.0));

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
    uint vertexIndex = uint(gl_VertexIndex);
    uint cellIndex = vertexIndex / 6u;
    uint cornerIndex = vertexIndex % 6u;
    uvec2 cell = uvec2(cellIndex % settings.gridResolution, cellIndex / settings.gridResolution);
    vec2 gridPosition = vec2(cell) + triangleCorners[cornerIndex];
    vec2 uv = gridPosition / float(settings.gridResolution);

    float height = sampleHeight(uv) * settings.heightScale;
    vec3 worldPosition = vec3(
        (uv.x - 0.5) * settings.terrainSize,
        height,
        (uv.y - 0.5) * settings.terrainSize);

    outTerrainUv = uv;
    gl_Position = settings.viewProjectionMatrix * vec4(worldPosition, 1.0);
}
