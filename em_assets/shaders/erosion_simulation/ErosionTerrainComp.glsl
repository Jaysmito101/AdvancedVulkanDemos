#version 450

#extension GL_EXT_nonuniform_qualifier : require

#include "NoiseUtils"

layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

layout(set = 0, binding = 3, r16) uniform writeonly image2D storageImages[];

layout(push_constant) uniform GenerationSettings {
    uint seed;
    uint heightmapDescriptorIndex;
} settings;

const int TERRAIN_NOISE_FBM = 0;
const int TERRAIN_NOISE_RIDGED = 1;
const int TERRAIN_NOISE_BILLOW = 2;
const int TERRAIN_MAX_NOISE_OCTAVES = 16;

float terrainFractalNoise(
    vec2 domain,
    int algorithm,
    int shape,
    float baseFrequency,
    float terrainResolution,
    float seed)
{
    float sum = 0.0;
    float amplitude = 1.0;
    float normalization = 0.0;
    const mat2 octaveRotation = mat2(0.8, -0.6, 0.6, 0.8);
    for (int octave = 0; octave < TERRAIN_MAX_NOISE_OCTAVES; ++octave) {
        float pixelsPerFeature = terrainResolution / max(2.0 * baseFrequency, 0.0001);
        if (pixelsPerFeature <= 2.0) {
            break;
        }
        float octaveWeight = smoothstep(2.0, 4.0, pixelsPerFeature);
        float noise = noiseUtilsBase2(domain, algorithm, seed + float(octave) * 11.73);
        if (shape == TERRAIN_NOISE_RIDGED) {
            noise = smoothstep(0.0, 1.0, 1.0 - abs(noise));
        } else if (shape == TERRAIN_NOISE_BILLOW) {
            noise = abs(noise) * 2.0 - 1.0;
        }
        sum += noise * amplitude * octaveWeight;
        normalization += amplitude * octaveWeight;
        domain = octaveRotation * domain * 2.0 + vec2(17.13, 9.71);
        baseFrequency *= 2.0;
        amplitude *= 0.5;
    }
    return sum / max(normalization, 0.0001);
}

void main()
{
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    ivec2 dimensions = imageSize(storageImages[settings.heightmapDescriptorIndex]);
    if (pixel.x >= dimensions.x || pixel.y >= dimensions.y) {
        return;
    }

    vec2 uv = vec2(pixel) / vec2(dimensions - 1);
    const float terrainCoordinateScale = 16.0;
    const float broadScale = 0.22;
    const float ridgeScale = 0.52;
    const float detailScale = 1.4;
    vec2 terrainPosition = uv * terrainCoordinateScale;
    float terrainResolution = float(dimensions.x);
    float noiseSeed = float(settings.seed);
    float broadShape = 0.5 + 0.5 * terrainFractalNoise(
        terrainPosition * broadScale,
        NOISEUTILS_ALGORITHM_SIMPLEX,
        TERRAIN_NOISE_FBM,
        terrainCoordinateScale * broadScale,
        terrainResolution,
        noiseSeed);
    float ridges = terrainFractalNoise(
        terrainPosition * ridgeScale + vec2(19.0, -7.0),
        NOISEUTILS_ALGORITHM_SIMPLEX,
        TERRAIN_NOISE_RIDGED,
        terrainCoordinateScale * ridgeScale,
        terrainResolution,
        noiseSeed);
    float detail = 0.5 + 0.5 * terrainFractalNoise(
        terrainPosition * detailScale,
        NOISEUTILS_ALGORITHM_PERLIN,
        TERRAIN_NOISE_BILLOW,
        terrainCoordinateScale * detailScale,
        terrainResolution,
        noiseSeed);
    float mountainMask = smoothstep(0.28, 0.72, broadShape);
    float height = 0.035 + 0.34 * broadShape + 0.50 * mountainMask * ridges + 0.12 * detail;

    imageStore(storageImages[settings.heightmapDescriptorIndex], pixel, vec4(clamp(height, 0.0, 1.0), 0.0, 0.0, 1.0));
}
