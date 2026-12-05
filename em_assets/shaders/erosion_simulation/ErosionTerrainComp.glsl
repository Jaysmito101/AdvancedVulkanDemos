#version 450

#extension GL_EXT_nonuniform_qualifier : require

layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(set = 0, binding = 3, r16) uniform writeonly image2D storageImages[];

layout(push_constant) uniform GenerationSettings {
    uint seed;
    uint heightmapDescriptorIndex;
} settings;

uint hashLattice(ivec2 point)
{
    uint hash = uint(point.x) * 0x8da6b343u;
    hash ^= uint(point.y) * 0xd8163841u;
    hash ^= settings.seed * 0xcb1ab31fu;
    hash ^= hash >> 13u;
    hash *= 0x85ebca6bu;
    hash ^= hash >> 16u;
    return hash;
}

float latticeValue(ivec2 point)
{
    return float(hashLattice(point) & 0x00ffffffu) / 16777215.0;
}

float valueNoise(vec2 position)
{
    ivec2 cell = ivec2(floor(position));
    vec2 local = fract(position);
    local = local * local * (3.0 - 2.0 * local);

    float lower = mix(latticeValue(cell), latticeValue(cell + ivec2(1, 0)), local.x);
    float upper = mix(latticeValue(cell + ivec2(0, 1)), latticeValue(cell + ivec2(1, 1)), local.x);
    return mix(lower, upper, local.y);
}

float fractalNoise(vec2 position)
{
    float sum = 0.0;
    float amplitude = 0.5;
    float normalization = 0.0;
    for (int octave = 0; octave < 5; ++octave) {
        sum += valueNoise(position) * amplitude;
        normalization += amplitude;
        position = position * 2.03 + vec2(13.1, -7.7);
        amplitude *= 0.5;
    }
    return sum / normalization;
}

float ridgedNoise(vec2 position)
{
    float sum = 0.0;
    float amplitude = 0.5;
    float normalization = 0.0;
    for (int octave = 0; octave < 5; ++octave) {
        float noise = valueNoise(position);
        sum += (1.0 - abs(noise * 2.0 - 1.0)) * amplitude;
        normalization += amplitude;
        position = position * 2.01 + vec2(-5.3, 11.9);
        amplitude *= 0.5;
    }
    return sum / normalization;
}

void main()
{
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    ivec2 dimensions = imageSize(storageImages[settings.heightmapDescriptorIndex]);
    if (pixel.x >= dimensions.x || pixel.y >= dimensions.y) {
        return;
    }

    vec2 uv = vec2(pixel) / vec2(dimensions - 1);
    vec2 terrainPosition = uv * 16.0;
    float broadShape = fractalNoise(terrainPosition * 0.22);
    float ridges = ridgedNoise(terrainPosition * 0.72);
    float detail = fractalNoise(terrainPosition * 2.4);
    float mountainMask = smoothstep(0.28, 0.72, broadShape);
    float height = 0.035 + 0.34 * broadShape + 0.50 * mountainMask * ridges + 0.12 * detail;

    imageStore(storageImages[settings.heightmapDescriptorIndex], pixel, vec4(clamp(height, 0.0, 1.0), 0.0, 0.0, 1.0));
}
