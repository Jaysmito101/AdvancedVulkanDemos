#ifndef NOISE_UTILS_GLSL
#define NOISE_UTILS_GLSL


const float NOISEUTILS_PI2 = 6.28318530718;
const int NOISEUTILS_ALGORITHM_SIMPLEX = 0;
const int NOISEUTILS_ALGORITHM_PERLIN = 1;

float noiseUtilsHash12(vec2 point, float seed)
{
    vec3 value = fract(vec3(point.xyx + seed) * 0.1031);
    value += dot(value, value.yzx + 33.33);
    return fract((value.x + value.y) * value.z);
}

vec2 noiseUtilsGradient2(vec2 cell, float seed)
{
    float angle = noiseUtilsHash12(cell + vec2(17.0, 41.0), seed + 7.13) * NOISEUTILS_PI2;
    return vec2(cos(angle), sin(angle));
}

float noiseUtilsSimplex2(vec2 position, float seed)
{
    const float skew = 0.366025404;
    const float unskew = 0.211324865;
    vec2 cell = floor(position + (position.x + position.y) * skew);
    vec2 local = position - cell + (cell.x + cell.y) * unskew;
    float lowerCorner = step(local.y, local.x);
    vec2 offset = vec2(lowerCorner, 1.0 - lowerCorner);
    vec2 second = local - offset + unskew;
    vec2 third = local - 1.0 + 2.0 * unskew;
    vec3 attenuation = max(0.5 - vec3(dot(local, local), dot(second, second), dot(third, third)), 0.0);

    vec3 contribution = attenuation * attenuation * attenuation * attenuation * vec3(
        dot(local, noiseUtilsGradient2(cell, seed)),
        dot(second, noiseUtilsGradient2(cell + offset, seed)),
        dot(third, noiseUtilsGradient2(cell + 1.0, seed)));
    return clamp(dot(contribution, vec3(70.0)), -1.0, 1.0);
}

float noiseUtilsPerlin2(vec2 position, float seed)
{
    vec2 cell = floor(position);
    vec2 local = fract(position);
    vec2 fade = local * local * local * (local * (local * 6.0 - 15.0) + 10.0);
    float n00 = dot(noiseUtilsGradient2(cell, seed), local);
    float n10 = dot(noiseUtilsGradient2(cell + vec2(1.0, 0.0), seed), local - vec2(1.0, 0.0));
    float n01 = dot(noiseUtilsGradient2(cell + vec2(0.0, 1.0), seed), local - vec2(0.0, 1.0));
    float n11 = dot(noiseUtilsGradient2(cell + 1.0, seed), local - vec2(1.0));
    return clamp(
        1.41421356 * mix(mix(n00, n10, fade.x), mix(n01, n11, fade.x), fade.y),
        -1.0,
        1.0);
}

float noiseUtilsBase2(vec2 position, int algorithm, float seed)
{
    if (algorithm == NOISEUTILS_ALGORITHM_PERLIN) {
        return noiseUtilsPerlin2(position, seed);
    }
    return noiseUtilsSimplex2(position, seed);
}

#endif // NOISE_UTILS_GLSL
