#ifndef __EMSCRIPTEN__
#define GLAD_GL_IMPLEMENTATION
#include <glad/gl.h>
#undef GLAD_GL_IMPLEMENTATION
#endif

#include "renderer.hpp"
#include "camp.hpp"
#include "camp_trees.hpp"
#include "drag_strip.hpp"
#include "track_flags.hpp"
#include "track_surface.hpp"
#include "grass_renderer.hpp"
#include "mmorp_zone.hpp"
#include "shader.hpp"
#include "shadow_sampling.hpp"
#include "zone_clouds.hpp"
#ifdef RACING_DXR
#include "path_tracing.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {

constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
constexpr glm::vec3 axle{0.0f, 0.0f, 1.0f};
constexpr float pi = 3.14159265f;
const glm::vec3 sunDirection = glm::normalize(glm::vec3(0.981f, 0.125f, 0.15f));
const glm::vec3 moonDirection = glm::normalize(glm::vec3(0.91f, 0.30f, 0.22f));
const glm::vec3 campSunDirection = glm::normalize(glm::vec3(0.83f, 0.40f, 0.27f));
const glm::vec3 zoneLightDirection = glm::normalize(glm::vec3(1.0f, 0.32f, 0.53f));

struct PropInstance {
    glm::vec3 center;
    glm::vec3 size;
    glm::vec2 rotation{1.0f, 0.0f}; // Cosine and sine of the angle around +Y.
};

glm::vec3 surfaceEmission(const Surface& surface, bool night, bool braking)
{
    const bool headlamp = surface.lightControl == LightControl::Headlamp;
    const bool emitting = headlamp || surface.lightControl == LightControl::Always ||
                          (surface.lightControl == LightControl::Night && night) ||
                          (surface.lightControl == LightControl::Brake && braking);
    return emitting ? surface.emission * (headlamp && night ? 1.65f : 1.0f) : glm::vec3(0.0f);
}

constexpr const char* vertexShader = R"glsl(
layout (location = 0) in vec3 position;
layout (location = 1) in vec3 normal;
layout (location = 2) in vec3 instanceCenter;
layout (location = 3) in vec3 instanceSize;
layout (location = 4) in vec2 uv;
layout (location = 5) in vec2 instanceRotation;

uniform mat4 uModel;
uniform mat4 uViewProjection;
uniform bool uInstanced;

out vec3 worldPosition;
out vec3 worldNormal;
out vec2 textureUV;

vec3 rotateInstance(vec3 value) {
    value.xz = mat2(instanceRotation.x, -instanceRotation.y, instanceRotation.y, instanceRotation.x) * value.xz;
    return value;
}

void main() {
    vec3 local = uInstanced ? rotateInstance(position * instanceSize) + instanceCenter : position;
    vec4 world = uModel * vec4(local, 1.0);
    worldPosition = world.xyz;
    worldNormal = uInstanced ? rotateInstance(normal / instanceSize) : transpose(inverse(mat3(uModel))) * normal;
    textureUV = uv;
    gl_Position = uViewProjection * world;
}
)glsl";

constexpr const char* skyLighting = R"glsl(
uniform bool uNight;
uniform vec3 uSunDirection;
const vec3 horizon = vec3(0.58, 0.69, 0.74);

vec3 skyRadiance(vec3 direction) {
    float height = max(direction.y, 0.0);
    float belowHorizon = smoothstep(0.0, 0.34, -direction.y);
    if (uNight) {
        vec3 sky = mix(vec3(0.040, 0.064, 0.105), vec3(0.003, 0.008, 0.025), pow(height, 0.42));
        return mix(sky, vec3(0.007, 0.010, 0.016), belowHorizon);
    }
    vec3 sky = mix(horizon, vec3(0.047, 0.19, 0.43), pow(height, 0.45));
    float nearSun = pow(max(dot(direction, uSunDirection), 0.0), 7.0);
    sky += vec3(0.20, 0.12, 0.044) * nearSun * (1.0 - height * 0.45);
    return mix(sky, vec3(0.094, 0.108, 0.119), belowHorizon);
}

float skyHash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float skyNoise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = fract(p);
    vec2 blend = f * f * (3.0 - 2.0 * f);
    return mix(mix(skyHash(cell), skyHash(cell + vec2(1, 0)), blend.x),
               mix(skyHash(cell + vec2(0, 1)), skyHash(cell + vec2(1)), blend.x), blend.y);
}

float cloudCover(vec3 direction) {
    if (direction.y <= 0.015) return 0.0;
    vec2 p = direction.xz / (direction.y + 0.13) * vec2(1.8, 1.2);
    float clouds = skyNoise(p) * 0.57 + skyNoise(p * 2.1) * 0.28 + skyNoise(p * 4.3) * 0.15;
    return smoothstep(0.49, 0.72, clouds) * smoothstep(0.015, 0.13, direction.y);
}

vec3 cloudedSky(vec3 direction, float cover) {
    vec3 cloud = uNight ? vec3(0.026, 0.038, 0.061) : vec3(0.91, 0.93, 0.95);
    return mix(skyRadiance(direction), cloud, cover * 0.66);
}

vec3 zoneSkyRadiance(vec3 ray) {
    const vec3 opening = normalize(vec3(1.0, 0.32, 0.53));
    float light = pow(max(0.0, dot(ray, opening)), 12.0);
    float mistHorizon = exp(-3.4 * abs(ray.y + 0.11));
    return mix(vec3(0.006, 0.003, 0.021), vec3(0.024, 0.019, 0.089), mistHorizon) +
           vec3(0.05, 0.20, 0.15) * light;
}
)glsl";

constexpr const char* materialFragment = R"glsl(
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 textureUV;

uniform vec3 uColor;
uniform vec3 uEye;
uniform vec4 uSurface;
uniform float uClearcoatRoughness;
uniform bool uThinLens;
uniform float uRefractionIndex;
uniform float uFoliageTransmission;
uniform vec3 uEmissive;
uniform float uLensTint;
uniform bool uGroundPass;
uniform bool uMenuLight;
uniform int uCourse;
uniform vec3 uOvalDimensions;
uniform bool uDetailedTrack;
uniform bool uTrackProp;
uniform bool uPoster;
uniform bool uSharedStrip;
uniform vec4 uAutobahnShape;
uniform vec2 uAutobahnOrigin;
uniform vec2 uZoneRoad;
uniform float uZoneTime;
uniform sampler2D uBaseColor;
uniform bool uTextured;
uniform vec2 uAlphaMask;
uniform float uGhostFade;
uniform bool uCampGround;
uniform float uGroundHeight;
uniform bool uReceivesVehicleLights;
uniform bool uSceneReflections;
uniform sampler2D uReflectionScene;
uniform highp samplerCube uReflectionEnvironment;
uniform float uEnvironmentRange;
uniform bool uPaint;
uniform mat4 uViewProjection;
uniform float uReflectionLogRange;

out vec4 pixelColor;

const int Autobahn = 3;
const int MmorpZone = 4;

float autobahnOffset(vec2 p) {
    float phase = p.x * uAutobahnShape.x;
    float center = uAutobahnShape.y * (1.0 - cos(phase));
    float slope = uAutobahnShape.y * uAutobahnShape.x * sin(phase);
    return abs(p.y - center) * inversesqrt(1.0 + slope * slope);
}

float roadPaint(float distanceToLine, float halfWidth, float aa) {
    return smoothstep(-aa, aa, distanceToLine + halfWidth) - smoothstep(-aa, aa, distanceToLine - halfWidth);
}

vec3 autobahnAlbedo(vec2 p, float across, float aa) {
    float median = uAutobahnShape.z;
    float lane = uAutobahnShape.w;
    float outerLine = median + 2.0 * lane;
    float paved = 1.0 - smoothstep(-aa, aa, across - median - 2.60 * lane);
    float phase = p.x * uAutobahnShape.x;
    float field = 1.0 + 0.16 * sin(15.0 * phase + p.y * 0.021) * cos(7.0 * phase - p.y * 0.041);
    vec3 verge = vec3(0.093, 0.155, 0.068) * field;
    vec3 pavement = vec3(0.084, 0.091, 0.101);
    float shoulder = smoothstep(-aa, aa, across - outerLine);
    float divider = 1.0 - smoothstep(-aa, aa, across - median);
    pavement *= 1.0 - 0.22 * shoulder - 0.16 * divider;
    float edgeLines = roadPaint(min(abs(across - median), abs(across - outerLine)), 0.105, aa);
    float dashPosition = abs(fract(p.x / 16.0 + 0.5) - 0.5) * 16.0;
    float dash = 1.0 - smoothstep(2.85, 3.15, dashPosition);
    float laneLine = dash * roadPaint(abs(across - median - lane), 0.085, aa);
    return mix(verge, mix(pavement, vec3(0.63, 0.64, 0.62), max(edgeLines, laneLine)), paved);
}

float sunlight(vec3 normal) {
    if (uNight && uCourse != 2 && uCourse != Autobahn) {
        return 0.0;
    }
    if (uMenuLight) return 1.0;
    float angle = max(0.0, dot(normal, uSunDirection));
    float bias = uGroundPass ? mix(0.00026, 0.00007, angle) : mix(0.0015, 0.00042, angle);
    if (uHasDistantShadow) bias *= 0.53;
    return sceneShadow(worldPosition, bias, uHasDistantShadow ? 3 : 2);
}

float softbox(vec3 ray, vec3 axis, vec3 right, vec2 size) {
    float facing = dot(ray, axis);
    vec2 offset = abs(vec2(dot(ray, right), dot(ray, cross(axis, right))));
    vec2 edge = 1.0 - smoothstep(size * 0.70, size, offset / max(facing, 0.001));
    return edge.x * edge.y * step(0.0, facing);
}

vec3 paintEnvironment(vec3 reflection) {
    if (uMenuLight) {
        vec3 studio = mix(vec3(0.043, 0.055, 0.078), vec3(0.47, 0.60, 0.77),
                          smoothstep(-0.12, 0.42, reflection.y));
        float key = softbox(reflection, vec3(-0.60, 0.80, 0.0), vec3(0, 0, 1), vec2(1.28, 0.19));
        float fill = softbox(reflection, vec3(0.0, 0.60, 0.80), vec3(1, 0, 0), vec2(0.95, 0.16));
        return studio + key * vec3(3.6, 3.8, 4.0) + fill * vec3(1.75, 2.02, 2.38);
    }
    if (reflection.y > 0.0) return cloudedSky(reflection, cloudCover(reflection));
    float groundMix = smoothstep(0.0, 0.15, -reflection.y);
    vec3 ground = uCourse == 2 ? vec3(0.125, 0.158, 0.084) :
                  uCourse == 1 ? vec3(0.31, 0.22, 0.15) : vec3(0.10, 0.13, 0.16);
    if (uCourse == 0) {
        float distanceToGround = max(0.0, worldPosition.y - uGroundHeight) / max(0.015, -reflection.y);
        vec2 grid = (worldPosition.xz + reflection.xz * distanceToGround) / 2.5;
        vec2 distanceToLine = abs(fract(grid + 0.5) - 0.5);
        float line = (1.0 - smoothstep(0.005, 0.03, min(distanceToLine.x, distanceToLine.y))) *
                     (1.0 - smoothstep(3.0, 12.0, distanceToGround));
        ground += line * vec3(0.10, 0.13, 0.13);
    } else if (uCourse == 1) {
        float t = max(0.0, worldPosition.y - uGroundHeight) / max(0.02, -reflection.y);
        vec2 p = worldPosition.xz + reflection.xz * t - vec2(0.0, uOvalDimensions.y);
        vec2 turn = vec2(max(abs(p.x) - uOvalDimensions.x, 0.0), p.y);
        float edge = abs(length(turn) - uOvalDimensions.y);
        ground = mix(vec3(0.10, 0.12, 0.14), ground,
                     smoothstep(uOvalDimensions.z - 0.28, uOvalDimensions.z + 0.28, edge));
    } else if (uCourse == Autobahn) {
        float t = max(0.0, worldPosition.y - uGroundHeight) / max(0.02, -reflection.y);
        vec2 p = worldPosition.xz + reflection.xz * t + uAutobahnOrigin;
        ground = autobahnAlbedo(p, autobahnOffset(p), 0.12);
    }
    return mix(skyRadiance(reflection), ground * (uNight ? 0.16 : 1.0), groundMix);
}

vec3 environmentCubemap(vec3 direction, float roughness) {
    return textureLod(uReflectionEnvironment, direction, roughness * 7.0).rgb * uEnvironmentRange;
}

vec3 refractiveGlass(vec3 view, vec3 normal, vec3 reflection, float fresnel, float roughness) {
    vec4 clip = uViewProjection * vec4(worldPosition, 1.0);
    vec2 uv = 0.5 + 0.5 * clip.xy / clip.w;
    vec4 behind = textureLod(uReflectionScene, uv, 0.0);
    float depthBehind = exp2(behind.a * uReflectionLogRange) - 1.0;
    vec3 refraction = refract(-view, normal, 1.0 / uRefractionIndex);
    // Project a short path into the shell and reject foreground geometry at the offset.
    float travel = clamp(depthBehind - clip.w, 0.0, 7.0);
    vec4 bent = uViewProjection * vec4(worldPosition + refraction * travel, 1.0);
    vec2 bentUv = 0.5 + 0.5 * bent.xy / bent.w;
    if (all(greaterThanEqual(bentUv, vec2(0.0))) && all(lessThanEqual(bentUv, vec2(1.0)))) {
        vec4 shifted = textureLod(uReflectionScene, bentUv, 0.0);
        float shiftedDepth = exp2(shifted.a * uReflectionLogRange) - 1.0;
        if (shiftedDepth >= clip.w - max(0.15, clip.w * 0.014)) behind = shifted;
    }
    if (behind.a >= 0.998) {
        // The opaque capture stores bare sky. Fill the transmitted ray with the Zone atmosphere.
        behind.rgb = mix(behind.rgb, environmentCubemap(refraction, roughness), 0.42);
    }

    float f0 = (uRefractionIndex - 1.0) / (uRefractionIndex + 1.0);
    float reflectance = mix(f0 * f0, 1.0, fresnel);
    vec3 reflected = environmentCubemap(reflection, roughness);
    float opening = max(dot(reflection, uSunDirection), 0.0);
    reflected += vec3(2.2, 3.0, 2.7) * (pow(opening, 88.0) + 0.17 * pow(opening, 16.0));
    vec3 cloudDirection = normalize(vec3(-0.52, 0.78, -0.32));
    vec3 cloudRight = normalize(cross(vec3(0, 1, 0), cloudDirection));
    float cloudHighlight = softbox(reflection, cloudDirection, cloudRight, vec2(0.25, 0.095));
    reflected += vec3(4.1, 5.4, 6.5) * cloudHighlight;
    vec3 transmitted = mix(behind.rgb * uColor, uColor * 0.13, uSurface.w);
    return mix(transmitted, reflected, reflectance);
}

vec4 sceneReflection(vec3 normal, vec3 direction) {
    vec3 start = worldPosition + normal * 0.035;
    float previousDistance = 0.0;
    for (int i = 1; i <= 13; ++i) {
        float stepIndex = float(i);
        float distance = stepIndex * (0.11 + stepIndex * 0.145);
        vec4 clip = uViewProjection * vec4(start + direction * distance, 1.0);
        if (clip.w <= 0.0) break;
        vec2 uv = 0.5 + 0.5 * clip.xy / clip.w;
        float edge = min(min(uv.x, uv.y), 1.0 - max(uv.x, uv.y));
        if (edge < 0.0) break;
        vec4 samplePoint = textureLod(uReflectionScene, uv, 0.0);
        float sceneDepth = exp2(samplePoint.a * uReflectionLogRange) - 1.0;
        float delta = clip.w - sceneDepth;
        float thickness = 0.16 + (distance - previousDistance) * 0.86 + sceneDepth * 0.025;
        if (samplePoint.a < 0.998 && delta >= 0.0 && delta < thickness) {
            float fade = smoothstep(0.0, 0.10, edge) *
                         (1.0 - smoothstep(thickness * 0.54, thickness, delta)) *
                         (1.0 - smoothstep(12.0, 26.0, distance));
            return vec4(samplePoint.rgb, fade);
        }
        previousDistance = distance;
    }
    return vec4(0.0);
}

void main() {
    if (uGhostFade > 0.0) {
        ivec2 p = ivec2(gl_FragCoord.xy);
        int rank = ((p.x ^ p.y) & 1) * 8 + (p.y & 1) * 4
                 + ((p.x ^ p.y) & 2) + ((p.y & 2) >> 1);
        if (float(rank) + 0.5 >= (1.0 - uGhostFade) * 16.0) discard;
    }
    vec3 toEye = uEye - worldPosition;
    float distanceToEye = length(toEye);
    vec3 view = toEye / max(distanceToEye, 0.0001);
    float fog = uCourse == 2 || uCourse == MmorpZone ? 0.0 :
        1.0 - exp(-distanceToEye * ((uCourse == 5 || uCourse == 1) ? 0.0017 : uCourse == Autobahn ? 0.0033 : 0.014));
    if (uGroundPass) {
        if (uCourse == MmorpZone) {
            vec3 normal = normalize(worldNormal);
            float sheen = pow(1.0 - abs(dot(view, normal)), 3.0);
            float s = textureUV.x, across = textureUV.y;
            float lateral = abs(across);
            float aa = max(fwidth(across), 0.015);
            float phase = s * 6.2831853 / uZoneRoad.x;
            float prism = 0.5 + 0.5 * sin(phase * 5.0 + view.y * 3.8 + across * 0.14);
            vec3 tint = mix(vec3(0.40, 0.12, 0.73), vec3(0.065, 0.64, 0.65), prism);
            vec3 base = mix(vec3(0.018, 0.022, 0.048), tint, 0.11 + 0.27 * sheen);
            float dashFrequency = floor(uZoneRoad.x / 9.0 + 0.5) / uZoneRoad.x;
            float dash = 1.0 - smoothstep(0.16, 0.16 + max(fwidth(s) * dashFrequency, 0.001),
                                         abs(fract(s * dashFrequency + 0.5) - 0.5));
            float lane = roadPaint(across, 0.045, aa) * dash;
            float edge = roadPaint(lateral - uZoneRoad.y + 0.22, 0.078, aa);
            float outer = smoothstep(uZoneRoad.y - 0.46 - aa, uZoneRoad.y - 0.46 + aa, lateral);
            float pulse = pow(0.5 + 0.5 * cos(phase * 24.0 - uZoneTime * 1.45), 7.0);
            float startDistance = s > 0.5 * uZoneRoad.x ? s - uZoneRoad.x : s;
            float checker = mod(floor(across * 2.55) + floor(startDistance * 4.5), 2.0);
            float start = 1.0 - smoothstep(0.44, 0.44 + max(fwidth(s), 0.01), abs(startDistance));
            base *= 1.0 + 0.32 * outer;
            base = mix(base, mix(vec3(0.08, 0.13, 0.18), vec3(0.74, 0.92, 0.96), checker), start);
            base += tint * (0.65 * lane + (1.50 + pulse * 0.90) * edge);
            base *= mix(0.17, 1.0, smoothstep(-0.25, 0.65, normal.y));
            if (uReceivesVehicleLights) base += base * vehicleLighting(worldPosition, normal);
            pixelColor = vec4(base, 1.0);
            return;
        }
        vec2 grid = worldPosition.xz / 2.5;
        vec2 width = max(fwidth(grid), vec2(0.0001));
        vec2 lines = 1.0 - smoothstep(vec2(0.0), width, abs(fract(grid + 0.5) - 0.5));
        float line = max(lines.x, lines.y) * (1.0 - smoothstep(12.0, 55.0, distanceToEye));
        vec3 asphalt = mix(uColor, vec3(0.15, 0.19, 0.205), line * 0.68);
        if (uCourse == 5) {
            vec2 p = worldPosition.xz;
            float z = abs(p.y);
            float aa = max(0.006, fwidth(p.y));
            float ax = max(0.01, fwidth(p.x));
            float grain = skyNoise(p * 36.0) * (1.0 - smoothstep(8.0, 28.0, distanceToEye));
            float wear = skyNoise(p * vec2(0.36, 11.0));
            float rubber = 1.0 - smoothstep(0.14, 0.65, abs(abs(z - 4.0) - 0.82));
            asphalt = vec3(0.072,0.081,0.093) * (0.77 + grain * 0.31 + wear * 0.22);
            asphalt *= 1.0 - rubber * (0.52 + 0.33 * wear) * (1.0 - smoothstep(14.0, 240.0, p.x));
            vec3 white = vec3(0.88,0.84,0.71);
            vec3 red = vec3(0.93,0.072,0.009);
            float shoulder = smoothstep(8.05-aa,8.05+aa,z);
            float stripe = 1.0 - smoothstep(0.105,0.105+aa,abs(z - 7.87));
            asphalt = mix(asphalt, red, shoulder);
            asphalt = mix(asphalt, white, stripe);
            if (!uSharedStrip) asphalt = mix(asphalt, vec3(0.95,0.52,0.027), 1.0-smoothstep(0.055,0.055+aa,abs(z-0.18)));
            float start = 1.0-smoothstep(0.12,0.12+ax,abs(p.x));
            float finish = 1.0-smoothstep(0.68,0.68+ax,abs(p.x-402.336));
            float check = mod(floor((p.x-402.336)/0.34)+floor(p.y/0.34),2.0);
            asphalt = mix(asphalt, white, start);
            asphalt = mix(asphalt, mix(vec3(0.01),white,check), finish);
            float sand = skyNoise(p * 0.24)*0.26 + 0.75 + grain*0.12;
            asphalt = mix(asphalt, vec3(0.62,0.34,0.16)*sand, smoothstep(9.2,9.4,z));
            if (uDetailedTrack) {
                asphalt = desertMaterial(asphalt,p,distanceToEye,smoothstep(9.2,9.4,z),z-4.0);
                float seam = abs(fract(p.x/6.0+.5)-.5)*6.0;
                asphalt *= 1.0-.35*(1.0-smoothstep(.012,.012+ax,seam))*(1.0-shoulder);
            }
        } else if (uCourse == 1) {
            asphalt = ovalMaterial(worldPosition.xz,uOvalDimensions,distanceToEye,
                                   max(.012,distanceToEye*.0014),uDetailedTrack);
        } else if (uCourse == Autobahn) {
            vec2 p = worldPosition.xz + uAutobahnOrigin;
            float across = autobahnOffset(p);
            asphalt = autobahnAlbedo(p, across, max(0.016, fwidth(across) * 0.5));
        }
        vec3 groundNormal = vec3(0, 1, 0);
        vec3 illumination = uNight ? vec3(0.16, 0.22, 0.30) : vec3(mix(0.44, 1.0, sunlight(groundNormal)));
        if (uReceivesVehicleLights) illumination += vehicleLighting(worldPosition, groundNormal);
        asphalt *= illumination;
        pixelColor = vec4(mix(asphalt, skyRadiance(-view), fog), 1.0);
        return;
    }

    float normalLengthSquared = dot(worldNormal, worldNormal);
    vec3 normal = normalLengthSquared > 1e-10
        ? worldNormal * inversesqrt(normalLengthSquared)
        : vec3(0.0, 1.0, 0.0);
    normal = faceforward(normal, -view, normal);
    float metallic = uSurface.x;
    float roughness = uSurface.y;
    float clearcoat = uSurface.z;
    float opacity = uSurface.w;

    vec3 reflection = reflect(-view, normal);
    float grazing = 1.0 - clamp(dot(normal, view), 0.0, 1.0);
    float grazingSquared = grazing * grazing;
    float fresnel = grazingSquared * grazingSquared * grazing;
    if (uRefractionIndex > 0.0) {
        pixelColor = vec4(refractiveGlass(view, normal, reflection, fresnel, roughness), 1.0);
        return;
    }
    vec3 averageSky = uCourse == MmorpZone ? vec3(0.065, 0.105, 0.165) :
                      (uNight ? vec3(0.017, 0.028, 0.048) : vec3(0.36, 0.43, 0.49));
    bool usePaintCubemap = uPaint && !uMenuLight;
    vec3 environment = usePaintCubemap ? environmentCubemap(reflection, roughness) :
                       mix(skyRadiance(reflection), averageSky, roughness * 0.72);
    float direct = sunlight(normal);
    float reflectedSun = pow(max(dot(reflection, uSunDirection), 0.0), mix(160.0, 12.0, roughness));
    environment += vec3(1.4, 1.15, 0.82) * direct * reflectedSun * (1.0 - roughness * 0.64);
    if (uThinLens) {
        float reflectance = 0.037 + 0.14 * fresnel;
        vec3 lensReflection = uMenuLight ? paintEnvironment(reflection) : environment;
        pixelColor = vec4(mix(lensReflection, uColor * lensReflection, 0.12), reflectance);
        return;
    }
    if (opacity < 1.0) {
        vec3 glass = mix(environment, uColor * (uNight ? 0.23 : 1.0), uLensTint);
        pixelColor = vec4(glass, clamp(opacity * 0.65 + fresnel * 0.40, 0.0, 1.0));
        return;
    }

    vec4 base = uTextured ? texture(uBaseColor, textureUV) : vec4(1.0);
    if (uAlphaMask.x >= 0.0 && base.a * uAlphaMask.y < uAlphaMask.x) discard;
    if (uPoster) {
        vec3 printColor = mix(vec3(.96),base.rgb,base.a);
        pixelColor = vec4(mix(printColor*(uNight?.72:1.0),skyRadiance(-view),fog),1.0);
        return;
    }
    vec3 albedo = uColor * base.rgb;
    if (uDetailedTrack && uTrackProp) albedo = trackStone(albedo,worldPosition);
    if (uCampGround && uCourse == Autobahn) {
        vec2 p = worldPosition.xz + uAutobahnOrigin;
        float across = autobahnOffset(p);
        albedo = autobahnAlbedo(p, across, max(0.016, fwidth(across) * 0.5));
        float phase = p.x * uAutobahnShape.x;
        float grain = sin(1630.0 * phase + p.y * 3.4) * sin(1240.0 * phase - p.y * 4.2);
        albedo *= 1.0 + 0.04 * grain;
    } else if (uCampGround) {
        vec2 p = worldPosition.xz * 0.006135923;
        float grain = sin(p.x * 181.0 + p.y * 139.0) * cos(p.x * 157.0 - p.y * 127.0);
        float patches = sin(p.x * 17.0 - p.y * 21.0) * sin(p.x * 11.0 + p.y * 15.0);
        albedo *= 1.0 + 0.055 * grain + 0.095 * patches;
    }
    float ambient = uNight ? (uCourse == 2 ? 0.23 : uCourse == Autobahn ? 0.16 : 0.06) :
        0.22 + 0.31 * (normal.y * 0.5 + 0.5);
    float daylight = ambient + (uNight ? 0.38 : 0.62) * direct * max(dot(normal, uSunDirection), 0.0);
    vec3 diffuse = albedo * daylight * (1.0 - metallic * 0.86);
    if (uNight && (uCourse == 2 || uCourse == Autobahn)) diffuse *= vec3(0.71, 0.84, 1.04);
    vec3 specular = mix(mix(vec3(0.045), albedo, metallic), vec3(1.0), fresnel * 0.72);
    vec3 shaded = diffuse + environment * specular;
    // Backlighting passes through the thin leaf without losing the leaf's shadow silhouette.
    float backlight = max(0.0, -dot(normal, uSunDirection)) * direct;
    shaded += albedo * uFoliageTransmission * backlight * (uNight ? 0.35 : 1.0);
    if (clearcoat > 0.0) {
        float coatGloss = 4.0 / max(uClearcoatRoughness * uClearcoatRoughness, 0.0055);
        float coatFresnel = 0.057 + 0.943 * fresnel;
        vec3 coat;
        if (usePaintCubemap) {
            coat = environmentCubemap(reflection, uClearcoatRoughness);
            if (uCourse != MmorpZone && reflection.y < 0.0) {
                float ground = 0.45 * smoothstep(0.0, 0.20, -reflection.y);
                coat = mix(coat, paintEnvironment(reflection), ground);
            }
        } else {
            coat = mix(paintEnvironment(reflection), averageSky, uClearcoatRoughness * 0.35);
        }
        if (!uMenuLight) {
            if (uSceneReflections && uFoliageTransmission == 0.0) {
                vec4 local = sceneReflection(normal, reflection);
                coat = mix(coat, local.rgb, local.a * 0.86);
            }
            float lightAngle = max(dot(normal, uSunDirection), 0.0);
            float coatSun = pow(max(dot(reflection, uSunDirection), 0.0), coatGloss);
            float sunShoulder = pow(max(dot(reflection, uSunDirection), 0.0), 0.17 * coatGloss);
            vec3 sunColor = uNight ? vec3(0.26, 0.36, 0.60) : vec3(1.0, 0.87, 0.69);
            coat += direct * lightAngle * sunColor * (0.65 * sunShoulder + 10.0 * coatSun);
        }
        float transmission = 1.0 - clearcoat * coatFresnel;
        shaded = shaded * transmission * transmission + coat * clearcoat * coatFresnel;
    }
    if (uReceivesVehicleLights) shaded += albedo * vehicleLighting(worldPosition, normal);
    shaded += albedo * campLighting(worldPosition, normal, false);
    shaded += uEmissive;
    pixelColor = vec4(mix(shaded, skyRadiance(-view), fog), 1.0);
}
)glsl";

constexpr const char* skyFragment = R"glsl(
in vec2 clipPosition;
uniform mat4 uClipToWorld;
uniform bool uMenu;
uniform bool uCamp;
uniform bool uZone;
uniform float uTime;
uniform float uMenuColor;
out vec4 pixelColor;

void main() {
    if (uMenu) {
        vec2 p = clipPosition * 0.5 + 0.5;
        float wave = sin(p.x * 5.2 - uTime * 0.32) * 0.060 + sin(p.x * 2.5 + uTime * 0.19) * 0.075;
        float sweep = p.y + p.x * 0.48 + wave;
        float dither = (skyHash(mod(gl_FragCoord.xy, 128.0)) - 0.5) * 0.026;
        float blue = smoothstep(0.75, 0.88, sweep + dither);
        vec3 tone = mix(vec3(0.83, 0.91, 0.96), vec3(0.25, 0.52, 0.71), blue);
        float ribbon = 1.0 - smoothstep(0.009, 0.014, abs(sweep - 0.755));
        float inner = 1.0 - smoothstep(0.024, 0.028, abs(sweep - 0.865));
        tone = mix(tone, vec3(0.40, 0.75, 0.91), ribbon * 0.72);
        tone = mix(tone, vec3(0.42, 0.68, 0.84), inner * 0.49);
        vec2 cell = fract(gl_FragCoord.xy / 6.0) - 0.5;
        float dotField = (1.0 - smoothstep(0.13, 0.34, length(cell))) *
                         smoothstep(0.69, 0.80, sweep) * (1.0 - smoothstep(0.92, 1.09, sweep));
        tone *= 1.0 - dotField * 0.20 + dither * 0.75;
        float halo = 1.0 - smoothstep(0.02, 0.54, length((p - vec2(0.77, 0.51)) * vec2(0.8, 1.0)));
        tone += halo * vec3(0.086, 0.10, 0.12);
        float speed = fract(p.x * 0.75 + p.y * 5.0 + uTime * 0.15);
        tone += vec3(0.055, 0.095, 0.12) * (1.0 - smoothstep(0.0, 0.021, abs(speed - 0.47))) * blue;
        float road = p.y + 0.24 * p.x + 0.035 * sin(5.0 * p.x + uTime * 0.27);
        float thinStripe = 1.0 - smoothstep(0.002, 0.004, abs(road - 0.349));
        float broadStripe = 1.0 - smoothstep(0.016, 0.019, abs(road - 0.315));
        tone = mix(tone, vec3(0.47, 0.75, 0.90), (thinStripe * 0.30 + broadStripe * 0.36) * smoothstep(0.45, 0.96, p.x));
        float paper = (1.0 - smoothstep(0.05, 0.55, p.x)) * 0.41;
        tone = mix(tone, vec3(0.87, 0.94, 0.98), paper);
        pixelColor = vec4(mix(vec3(1.0), tone, uMenuColor), 1.0);
        return;
    }
    vec3 ray = normalize((uClipToWorld * vec4(clipPosition, 1.0, 1.0)).xyz);
    if (uZone) {
        pixelColor = vec4(zoneSkyRadiance(ray), 1.0);
        return;
    }
    float cover = cloudCover(ray);
    vec3 sky = cloudedSky(ray, cover);
    if (ray.y > 0.0) {
        float sun = smoothstep(0.99962, 0.9998, dot(ray, uSunDirection));
        if (!uNight) {
            sky += vec3(4.8, 3.9, 2.5) * sun;
        } else if (uCamp) {
            float moon = smoothstep(0.99986, 0.99991, dot(ray, uSunDirection));
            sky += vec3(1.5, 1.72, 2.1) * moon * (1.0 - cover * 0.63);
        }
    }
    pixelColor = vec4(sky, 1.0);
}
)glsl";

constexpr const char* environmentFragment = R"glsl(
in vec2 clipPosition;
uniform int uFace;
uniform bool uZone;
uniform vec3 uZoneOrigin;
uniform float uEnvironmentRange;
out vec4 pixelColor;

// The face order and axes match OpenGL's cubemap lookup convention.
vec3 cubeDirection(vec2 p) {
    if (uFace == 0) return vec3(1.0, -p.y, -p.x);
    if (uFace == 1) return vec3(-1.0, -p.y, p.x);
    if (uFace == 2) return vec3(p.x, 1.0, p.y);
    if (uFace == 3) return vec3(p.x, -1.0, -p.y);
    if (uFace == 4) return vec3(p.x, -p.y, 1.0);
    return vec3(-p.x, -p.y, -1.0);
}

void main() {
    vec3 ray = normalize(cubeDirection(clipPosition));
    vec3 radiance;
    if (uZone) {
        vec4 clouds = marchZoneClouds(uZoneOrigin, ray, 490.0, 0.0, 48, 0.5);
        radiance = (zoneSkyRadiance(ray) * clouds.a + clouds.rgb) * 2.9;
    } else {
        float cover = cloudCover(ray);
        vec3 sky = skyRadiance(ray);
        if (uNight) {
            float moonGlow = pow(max(dot(ray, uSunDirection), 0.0), 28.0);
            radiance = mix(sky, vec3(0.054, 0.072, 0.11), cover * 0.75);
            radiance += vec3(0.073, 0.096, 0.15) * moonGlow;
        } else {
            radiance = mix(sky * 1.15, vec3(2.35, 2.47, 2.60), cover * 0.88);
        }
    }
    pixelColor = vec4(radiance / uEnvironmentRange, 1.0);
}
)glsl";

void compileShader(GLuint shader, const char* source)
{
#ifdef __EMSCRIPTEN__
    constexpr const char* header = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
#else
    constexpr const char* header = "#version 330 core\n";
#endif
    const char* sources[]{header, source};
    glShaderSource(shader, 2, sources, nullptr);
    glCompileShader(shader);
    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success != GL_TRUE) {
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        throw std::runtime_error(std::string("Shader compilation failed: ") + log);
    }
}

} // namespace

GLuint createShaderProgram(const char* vertexSource, const char* fragmentSource)
{
    const GLuint vertex = glCreateShader(GL_VERTEX_SHADER);
    const GLuint fragment = glCreateShader(GL_FRAGMENT_SHADER);
    const GLuint program = glCreateProgram();
    try {
        compileShader(vertex, vertexSource);
        compileShader(fragment, fragmentSource);
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);

        GLint success = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (success != GL_TRUE) {
            char log[2048]{};
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            throw std::runtime_error(std::string("Shader linking failed: ") + log);
        }
    } catch (...) {
        glDeleteProgram(program);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        throw;
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    return program;
}

namespace {

// Group static track geometry by material so each color takes one draw call.
struct TrackGeometry {
    using V = glm::vec3;
    std::map<std::pair<int,unsigned>,MeshPart> batches;
    void quad(V a,V b,V c,V d,unsigned color,float /* Wii U baked shade */=1.f,int group=0) {
        auto& mesh = batches[{group,color}];
        const auto n = glm::normalize(glm::cross(b-a,c-a));
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (auto point : {a,b,c,d}) mesh.vertices.push_back({point,n});
        mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2,first,first+2,first+3});
        const auto rgb = V(color>>16,(color>>8)&255,color&255)/255.f;
        mesh.surface.color = glm::pow(rgb,V(2.2f));
        if (group || color==0x52ffb2) mesh.surface.emission = mesh.surface.color*5.f;
    }
    void box(V lo,V hi,unsigned color) {
        V x(hi.x-lo.x,0,0), y(0,hi.y-lo.y,0), z(0,0,hi.z-lo.z);
        quad(lo,lo+z,lo+z+y,lo+y,color);
        quad(hi,hi-y,hi-y-z,hi-z,color);
        quad(lo,lo+y,lo+y+x,lo+x,color);
        quad(hi,hi-x,hi-x-y,hi-y,color);
        quad(lo,lo+x,lo+x+z,lo+z,color);
        quad(hi,hi-z,hi-z-x,hi-x,color);
    }
    void oval() {
        for(int i=0;i<dustline::count;++i)
            for(float edge : {dustline::outer,dustline::inner}) dustline::barrier(*this,i,edge);
        dustline::gantry(*this);
        dustline::mesas(*this);
        dragway::lettering([&](V p,V u,V v,unsigned color){quad(p,p+u,p+u+v,p+v,color);},
                           {dustline::start-.06f,5.23f,0},{0,0,1},.148f,"DUSTLINE",0xfff6da);
    }
};

MeshPart makeGround(float height)
{
    constexpr float edge = 10000.0f;
    MeshPart plane;
    plane.vertices = {
        {{-edge, height, -edge}, up},
        {{-edge, height,  edge}, up},
        {{ edge, height,  edge}, up},
        {{ edge, height, -edge}, up},
    };
    plane.indices = {0, 1, 2, 0, 2, 3};
    plane.surface.color = {0.068f, 0.083f, 0.094f};
    return plane;
}

MeshPart makeCampProp(CampProp kind)
{
    constexpr std::array<glm::vec3, 4> colors{{
        {0.24f, 0.145f, 0.092f}, {0.34f, 0.27f, 0.20f},
        {0.35f, 0.245f, 0.145f}, {0.39f, 0.47f, 0.39f},
    }};
    constexpr std::array<glm::vec3, 8> cube{{
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f},
        {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f},
    }};
    MeshPart mesh;
    mesh.surface.color = colors[static_cast<std::size_t>(kind)];
    const auto triangle = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        const auto index = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto normal = glm::normalize(glm::cross(b - a, c - a));
        mesh.vertices.insert(mesh.vertices.end(), {{a, normal}, {b, normal}, {c, normal}});
        mesh.indices.insert(mesh.indices.end(), {index, index + 1, index + 2});
    };
    const auto face = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
        triangle(a, b, c);
        triangle(a, c, d);
    };
    if (kind == CampProp::Canvas) {
        constexpr glm::vec3 left{-0.5f, 0.5f, 0.0f}, right{0.5f, 0.5f, 0.0f};
        triangle(cube[0], cube[3], left);
        triangle(cube[2], cube[1], right);
        face(cube[1], cube[0], left, right);
        face(cube[3], cube[2], right, left);
    } else {
        face(cube[0], cube[1], cube[2], cube[3]);
        face(cube[7], cube[6], cube[5], cube[4]);
        face(cube[1], cube[0], cube[4], cube[5]);
        face(cube[3], cube[2], cube[6], cube[7]);
        face(cube[0], cube[3], cube[7], cube[4]);
        face(cube[2], cube[1], cube[5], cube[6]);
    }
    return mesh;
}

std::array<MeshPart, 2> makeStreetlight()
{
    struct Ring { glm::vec2 center; float radius; }; // Height and reach toward the road.
    const auto tube = [](MeshPart& mesh, std::initializer_list<Ring> rings, float heightScale = 1.0f) {
        constexpr unsigned sides = 10;
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (auto ring = rings.begin(); ring != rings.end(); ++ring) {
            const auto before = ring == rings.begin() ? ring : ring - 1;
            const auto after = ring + 1 == rings.end() ? ring : ring + 1;
            const glm::vec2 axis = glm::normalize(after->center - before->center);
            const auto row = static_cast<unsigned>(ring - rings.begin());
            for (unsigned side = 0; side < sides; ++side) {
                const float angle = 2.0f * pi * side / sides;
                const glm::vec3 outward{std::cos(angle), -axis.y * std::sin(angle), axis.x * std::sin(angle)};
                const glm::vec3 center{0, ring->center.x, ring->center.y};
                mesh.vertices.push_back({
                    center + outward * glm::vec3(1.0f, heightScale, 1.0f) * ring->radius,
                    glm::normalize(outward / glm::vec3(1.0f, heightScale, 1.0f))});
                if (row == 0) continue;
                const auto a = first + row * sides + side;
                const auto b = first + row * sides + (side + 1) % sides;
                mesh.indices.insert(mesh.indices.end(), {a - sides, b - sides, a, b - sides, b, a});
            }
        }
    };
    std::array<MeshPart, 2> parts;
    auto& steel = parts[0];
    steel.surface.color = {0.18f, 0.19f, 0.18f};
    steel.surface.metallic = 0.48f;
    steel.surface.roughness = 0.58f;
    tube(steel, {{{-0.025f, 0.0f}, 0.17f}, {{0.22f, 0.0f}, 0.17f}, {{0.29f, 0.0f}, 0.106f},
                 {{4.70f, 0.0f}, 0.076f}, {{5.42f, 0.12f}, 0.065f}, {{5.92f, 0.46f}, 0.057f},
                 {{6.21f, 1.05f}, 0.051f}, {{6.27f, 1.58f}, 0.046f}, {{6.27f, 2.34f}, 0.044f}});
    tube(steel, {{{campStreetlightHeight, campStreetlightArm - 0.45f}, 0.042f},
                 {{campStreetlightHeight, campStreetlightArm - 0.23f}, 0.18f},
                 {{campStreetlightHeight, campStreetlightArm + 0.19f}, 0.17f},
                 {{campStreetlightHeight, campStreetlightArm + 0.38f}, 8e-4f}}, 0.62f);
    auto& lens = parts[1];
    lens.surface.color = {0.54f, 0.45f, 0.32f};
    lens.surface.roughness = 0.33f;
    lens.surface.emission = {7.0f, 4.7f, 2.2f};
    lens.surface.lightControl = LightControl::Night;
    constexpr float lensHeight = campStreetlightHeight - 0.105f;
    tube(lens, {{{lensHeight, campStreetlightArm - 0.25f}, 8e-4f}, {{lensHeight, campStreetlightArm - 0.14f}, 0.138f},
                {{lensHeight, campStreetlightArm + 0.17f}, 0.14f}, {{lensHeight, campStreetlightArm + 0.30f}, 8e-4f}}, 0.38f);
    return parts;
}

} // namespace

Renderer::MeshBuffer::MeshBuffer(const MeshPart& part)
    : indexCount_(static_cast<GLsizei>(part.indices.size())), surface_(part.surface),
      mirrorAcrossBody_(part.mirrorAcrossBody), carPart_(part.carPart),
      alphaCutoff_(part.alphaCutoff), alphaFactor_(part.alphaFactor)
{
#ifdef RACING_DXR
    if (PathTracer::available()) pathMesh_ = std::make_shared<MeshPart>(part);
#endif
    glGenVertexArrays(1, &vertexArray_);
    glGenBuffers(1, &vertexBuffer_);
    glGenBuffers(1, &indexBuffer_);

    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, part.vertices.size() * sizeof(Vertex), part.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, part.indices.size() * sizeof(std::uint32_t), part.indices.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(4);
    glBindVertexArray(0);
    if (part.baseColor) {
        const auto& image = *part.baseColor;
        glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, image.width, image.height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, image.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glGenerateMipmap(GL_TEXTURE_2D);
    }
}

Renderer::MeshBuffer::MeshBuffer(MeshBuffer&& other) noexcept
    : vertexArray_(std::exchange(other.vertexArray_, 0)),
      vertexBuffer_(std::exchange(other.vertexBuffer_, 0)),
      indexBuffer_(std::exchange(other.indexBuffer_, 0)),
      texture_(std::exchange(other.texture_, 0)), indexCount_(other.indexCount_), surface_(other.surface_),
      mirrorAcrossBody_(other.mirrorAcrossBody_), carPart_(other.carPart_),
      alphaCutoff_(other.alphaCutoff_), alphaFactor_(other.alphaFactor_)
#ifdef RACING_DXR
      , pathMesh_(std::move(other.pathMesh_))
#endif
{
}

Renderer::MeshBuffer::~MeshBuffer()
{
    glDeleteVertexArrays(1, &vertexArray_);
    glDeleteBuffers(1, &vertexBuffer_);
    glDeleteBuffers(1, &indexBuffer_);
    glDeleteTextures(1, &texture_);
}

void Renderer::MeshBuffer::streamVertices(const MeshPart& mesh)
{
    glBindBuffer(GL_ARRAY_BUFFER,vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER,mesh.vertices.size()*sizeof(Vertex),mesh.vertices.data(),GL_STREAM_DRAW);
}

void Renderer::MeshBuffer::draw() const
{
    glBindVertexArray(vertexArray_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
}

void Renderer::MeshBuffer::drawInstances(GLuint buffer, GLsizei count) const
{
    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    const auto attribute = [](GLuint location, GLint size, std::size_t offset) {
        glEnableVertexAttribArray(location);
        glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, sizeof(PropInstance),
                              reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(location, 1);
    };
    attribute(2, 3, offsetof(PropInstance, center));
    attribute(3, 3, offsetof(PropInstance, size));
    attribute(5, 2, offsetof(PropInstance, rotation));
    glDrawElementsInstanced(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr, count);
}

class Renderer::CampRender {
    static constexpr auto propCount = static_cast<std::size_t>(CampProp::Tree);
    static constexpr auto batchCount = propCount + campTreeVariantCount * campTreeLodCount;
    using ShadowCounts = std::array<GLsizei, batchCount>;

    static std::size_t treeBatch(std::size_t variant, std::size_t lod)
    {
        return propCount + variant * campTreeLodCount + lod;
    }

public:
    CampRender(const SceneryQuality& quality, Course course)
        : quality_(quality), course_(course), grass_(quality_)
    {
        if (quality_.distantShadowExtent > 0.0f) {
            distantShadow_ = std::make_unique<SunShadow>(quality_.shadowResolution);
        }
        for (std::size_t i = 0; i < propCount; ++i) {
            const auto kind = static_cast<CampProp>(i);
            if (kind == CampProp::Streetlight) {
                for (const auto& part : makeStreetlight()) meshes_[i].emplace_back(part);
            } else {
                meshes_[i].emplace_back(makeCampProp(kind));
            }
        }
        const auto trees = buildCampTrees(quality_.nearestTreeLod);
        for (std::size_t variant = 0; variant < trees.size(); ++variant) {
            for (std::size_t lod = quality_.nearestTreeLod; lod < trees[variant].size(); ++lod) {
                const auto& tree = trees[variant][lod];
                auto& batch = meshes_[treeBatch(variant, lod)];
                batch.reserve(2);
                batch.emplace_back(tree.bark);
                batch.emplace_back(tree.foliage);
            }
        }
        glGenBuffers(static_cast<GLsizei>(buffers_.size()), buffers_.data());
    }

    ~CampRender() { glDeleteBuffers(static_cast<GLsizei>(buffers_.size()), buffers_.data()); }

    void update(const CampWorld& world, const glm::vec3& position, const glm::vec3& eye, float screenScale)
    {
        if (seed_ != world.seed()) {
            seed_ = world.seed();
            chunks_.clear();
        }
        const auto center = world.tileAt(position);
        const bool extended = quality_.viewDistance > 530.0f;
        const double streamRadius = quality_.viewDistance / campTerrainTileSize + 1.5;
        const auto span = static_cast<std::int64_t>(std::ceil(streamRadius));
        const std::int64_t along = extended ? span : 3;
        const std::int64_t across = extended ? span : 2;
        const auto distance = [&](const CampTile& tile) {
            const auto dx = tile[0] - center[0], dz = tile[1] - center[1];
            return dx * dx + dz * dz;
        };
        const auto visible = [&](const CampTile& tile) {
            return extended ? distance(tile) <= streamRadius * streamRadius
                : std::abs(tile[0] - center[0]) <= along && std::abs(tile[1] - center[1]) <= across;
        };
        for (auto it = chunks_.begin(); it != chunks_.end();) {
            if (!visible(it->first)) it = chunks_.erase(it);
            else ++it;
        }
        struct Request { CampTile key; int stride; };
        std::vector<Request> missing;
        for (auto x = center[0] - along; x <= center[0] + along; ++x) {
            for (auto z = center[1] - across; z <= center[1] + across; ++z) {
                const CampTile key{x, z};
                if (!visible(key)) continue;
                const auto found = chunks_.find(key);
                const auto dist = distance(key);
                const int stride = !extended || dist <= 13 ? 1 : (dist <= 43 ? 2 : 4);
                if (found == chunks_.end() || found->second.stride > stride) missing.push_back({key, stride});
            }
        }
        std::sort(missing.begin(), missing.end(), [&](const Request& a, const Request& b) {
            return distance(a.key) < distance(b.key);
        });
        const bool nearWork = !missing.empty() && missing.front().stride == 1;
        const std::size_t budget = chunks_.empty() ? 9 : (extended && !nearWork ? 24 : 4);
        for (std::size_t i = 0; i < std::min(budget, missing.size()); ++i) {
            const auto& request = missing[i];
            CampChunk data = world.buildChunk(request.key, request.stride);
            glm::vec3 low(std::numeric_limits<float>::max()), high = -low;
            for (const auto& surface : data.surfaces) {
                for (const auto& vertex : surface.vertices) {
                    low = glm::min(low, vertex.position);
                    high = glm::max(high, vertex.position);
                }
            }
            Chunk chunk{data.origin, request.stride, (low + high) * 0.5f, (high - low) * 0.5f, {}, {}, std::move(data.props)};
            for (const auto& surface : data.surfaces) {
                if (!surface.indices.empty()) chunk.surfaces.emplace_back(surface);
            }
            for (const auto& structure : data.structures) chunk.structures.emplace_back(structure);
            chunks_.insert_or_assign(request.key, std::move(chunk));
        }

        for (auto& props : instances_) props.clear();
        streetlights_ = {};
        std::array<float, campLightCount> lampDistances;
        lampDistances.fill(std::numeric_limits<float>::max());
        for (const auto& entry : chunks_) {
            const Chunk& chunk = entry.second;
            const glm::vec3 origin = world.localOrigin(chunk.origin);
            const auto separation = glm::max(glm::abs(origin + chunk.boundsCenter - eye) - chunk.boundsHalf - 9.0f, 0.0f);
            if (glm::dot(separation, separation) > quality_.propDistance * quality_.propDistance) continue;
            for (const auto& prop : chunk.props) {
                const glm::vec3 centerPoint = origin + prop.center;
                const glm::vec3 size = prop.size;
                const float distanceToEye = std::max(glm::length(centerPoint - eye), 1.0f);
                if (distanceToEye > quality_.propDistance) continue;
                const float apparentHeight = size.y * screenScale / distanceToEye;
                if (prop.kind == CampProp::Tree) {
                    if (apparentHeight < quality_.minTreePixels) continue;
                    const bool near = quality_.nearestTreeLod == 0 && apparentHeight > quality_.nearTreePixels;
                    const std::size_t lod = near ? 0 : apparentHeight > quality_.midTreePixels ? 1 : 2;
                    instances_[treeBatch(prop.treeVariant, lod)].push_back({
                        centerPoint - up * (size.y * 0.5f), glm::vec3(size.y),
                        {std::cos(prop.rotation), std::sin(prop.rotation)}});
                    continue;
                }
                if (prop.kind == CampProp::Streetlight) {
                    const glm::vec3 root = centerPoint - up * (size.y * 0.5f);
                    const glm::vec2 rotation{std::cos(prop.rotation), std::sin(prop.rotation)};
                    instances_[static_cast<std::size_t>(prop.kind)].push_back({root, glm::vec3(1.0f), rotation});
                    const glm::vec3 lamp = root + glm::vec3(rotation.y * campStreetlightArm,
                        campStreetlightHeight - 0.19f, rotation.x * campStreetlightArm);
                    const auto next = std::lower_bound(lampDistances.begin(), lampDistances.end(), distanceToEye);
                    if (next != lampDistances.end()) {
                        const auto slot = next - lampDistances.begin();
                        std::move_backward(next, lampDistances.end() - 1, lampDistances.end());
                        std::move_backward(streetlights_.begin() + slot, streetlights_.end() - 1, streetlights_.end());
                        *next = distanceToEye;
                        streetlights_[slot] = {lamp, 17.0f};
                    }
                    continue;
                }
                if (apparentHeight >= 2.0f) instances_[static_cast<std::size_t>(prop.kind)].push_back({centerPoint, size});
            }
        }
        for (std::size_t i = 0; i < instances_.size(); ++i) {
            auto& batch = instances_[i];
            if (batch.empty()) {
                localShadowCounts_[i] = distantShadowCounts_[i] = 0;
                continue;
            }
            const auto within = [&](const PropInstance& instance, float extent) {
                const glm::vec3 offset = instance.center - position;
                const float radius = extent * 2.45f + glm::length(instance.size) * 0.5f;
                return glm::dot(offset, offset) < radius * radius;
            };
            const auto localEnd = std::partition(batch.begin(), batch.end(), [&](const PropInstance& instance) {
                return within(instance, quality_.shadowExtent);
            });
            localShadowCounts_[i] = static_cast<GLsizei>(localEnd - batch.begin());
            if (distantShadow_) {
                const auto distantEnd = std::partition(localEnd, batch.end(), [&](const PropInstance& instance) {
                    return within(instance, quality_.distantShadowExtent);
                });
                distantShadowCounts_[i] = static_cast<GLsizei>(distantEnd - batch.begin());
            }
            glBindBuffer(GL_ARRAY_BUFFER, buffers_[i]);
            glBufferData(GL_ARRAY_BUFFER, batch.size() * sizeof(PropInstance), batch.data(), GL_STREAM_DRAW);
        }
        grass_.update(world, position);
    }

    const SceneryQuality& quality() const { return quality_; }
    Course course() const { return course_; }
    const GrassRenderer& grass() const { return grass_; }
    const CampLights& streetlights() const { return streetlights_; }
    SunShadow* distantShadow() const { return distantShadow_.get(); }

#ifdef RACING_DXR
    template<class Draw>
    void traceGeometry(const CampWorld& world, Draw draw) const
    {
        const glm::mat4 identity(1.0f);
        for (const auto& entry : chunks_) {
            const auto& chunk = entry.second;
            const auto transform = glm::translate(identity, world.localOrigin(chunk.origin));
            for (const auto& surface : chunk.surfaces) draw(surface, transform, 2u);
            for (const auto& structure : chunk.structures) draw(structure, transform, 0u);
        }
        for (std::size_t batch = 0; batch < batchCount; ++batch) {
            for (const auto& instance : instances_[batch]) {
                const float c = instance.rotation.x, s = instance.rotation.y;
                const glm::mat4 transform{{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}, {instance.center, 1.0f}};
                const auto scaled = glm::scale(transform, instance.size);
                for (const auto& mesh : meshes_[batch]) draw(mesh, scaled, 0u);
            }
        }
    }
#endif

    template<class Draw>
    void drawSurfaces(const CampWorld& world, const glm::mat4& clip, Draw draw) const
    {
        const auto rows = glm::transpose(clip);
        const std::array<glm::vec4, 6> planes{rows[3] + rows[0], rows[3] - rows[0],
            rows[3] + rows[1], rows[3] - rows[1], rows[3] + rows[2], rows[3] - rows[2]};
        for (const auto& entry : chunks_) {
            const Chunk& chunk = entry.second;
            const auto origin = world.localOrigin(chunk.origin);
            const auto center = glm::vec4(origin + chunk.boundsCenter, 1.0f);
            const auto half = chunk.boundsHalf + glm::vec3(0.0f, 1.0f, 0.0f);
            if (std::any_of(planes.begin(), planes.end(), [&](const auto& plane) {
                return glm::dot(plane, center) + glm::dot(glm::abs(glm::vec3(plane)), half) < 0.0f;
            })) continue;
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), origin);
            for (const auto& surface : chunk.surfaces) draw(surface, model, true);
            for (const auto& structure : chunk.structures) draw(structure, model, false);
        }
    }

    template<class Draw>
    void drawProps(Draw draw, const ShadowCounts* counts = nullptr) const
    {
        for (std::size_t batch = 0; batch < batchCount; ++batch) {
            const auto count = counts ? (*counts)[batch] : static_cast<GLsizei>(instances_[batch].size());
            if (count == 0) continue;
            for (const auto& mesh : meshes_[batch]) {
                draw(mesh, buffers_[batch], count);
            }
        }
    }

    template<class Draw>
    void drawShadowProps(bool distant, Draw draw) const
    {
        drawProps(draw, distant ? &distantShadowCounts_ : &localShadowCounts_);
    }

private:
    struct Chunk {
        glm::dvec2 origin;
        int stride;
        glm::vec3 boundsCenter;
        glm::vec3 boundsHalf;
        std::vector<MeshBuffer> surfaces;
        std::vector<MeshBuffer> structures;
        std::vector<CampPlacement> props;
    };
    const SceneryQuality quality_;
    const Course course_;
    GrassRenderer grass_;
    std::unique_ptr<SunShadow> distantShadow_;
    std::uint32_t seed_ = 0;
    std::map<CampTile, Chunk> chunks_;
    std::array<std::vector<MeshBuffer>, batchCount> meshes_;
    std::array<std::vector<PropInstance>, batchCount> instances_;
    CampLights streetlights_{};
    ShadowCounts localShadowCounts_{};
    ShadowCounts distantShadowCounts_{};
    std::array<GLuint, batchCount> buffers_{};
};

Renderer::Renderer(const CarAsset& asset, const std::filesystem::path& assets)
    : assetDirectory_(assets), slimWalkAsset_(assets / "slim-walk.glb"), ground_(makeGround(asset.groundHeight)), quality_(sceneryQuality()),
      shadow_(std::make_unique<SunShadow>(quality_.shadowResolution))
{
    body_.reserve(asset.body.size());
    for (const MeshPart& part : asset.body) {
        body_.emplace_back(part);
    }
    wheel_.reserve(asset.wheel.size() + asset.brakeDisc.size());
    for (const MeshPart& part : asset.wheel) {
        wheel_.emplace_back(part);
    }
    for (const MeshPart& part : asset.brakeDisc) {
        wheel_.emplace_back(part);
    }
    caliper_.reserve(asset.brakeCaliper.size());
    for (const MeshPart& part : asset.brakeCaliper) {
        caliper_.emplace_back(part);
    }

    const std::string materialCode = std::string(skyLighting) + shadowSamplingGlsl +
        vehicleLightingGlsl + campLightingGlsl + trackSurface + materialFragment;
    const std::string skyCode = std::string(skyLighting) + skyFragment;
    program_ = createShaderProgram(vertexShader, materialCode.c_str());
    try {
        skyProgram_ = createShaderProgram(fullscreenVertex, skyCode.c_str());
    } catch (...) {
        glDeleteProgram(program_);
        throw;
    }
    glGenVertexArrays(1, &skyArray_);
    glGenTextures(1, &whiteTexture_);
    glBindTexture(GL_TEXTURE_2D, whiteTexture_);
    constexpr std::array<unsigned char, 4> white{255, 255, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "uBaseColor"), 4);
    glUniform1i(glGetUniformLocation(program_, "uReflectionScene"), 6);
    glUniform1i(glGetUniformLocation(program_, "uReflectionEnvironment"), 7);
    skyClipToWorld_ = glGetUniformLocation(skyProgram_, "uClipToWorld");
    skyNight_ = glGetUniformLocation(skyProgram_, "uNight");
    skyCamp_ = glGetUniformLocation(skyProgram_, "uCamp");
    skySunDirection_ = glGetUniformLocation(skyProgram_, "uSunDirection");
    model_ = glGetUniformLocation(program_, "uModel");
    instanced_ = glGetUniformLocation(program_, "uInstanced");
    textured_ = glGetUniformLocation(program_, "uTextured");
    alphaMask_ = glGetUniformLocation(program_, "uAlphaMask");
    ghostFade_ = glGetUniformLocation(program_, "uGhostFade");
    campGround_ = glGetUniformLocation(program_, "uCampGround");
    viewProjection_ = glGetUniformLocation(program_, "uViewProjection");
    color_ = glGetUniformLocation(program_, "uColor");
    receivesVehicleLights_ = glGetUniformLocation(program_, "uReceivesVehicleLights");
    sceneReflections_ = glGetUniformLocation(program_, "uSceneReflections");
    reflectionLogRange_ = glGetUniformLocation(program_, "uReflectionLogRange");
    environmentRange_ = glGetUniformLocation(program_, "uEnvironmentRange");
    paint_ = glGetUniformLocation(program_, "uPaint");
    vehicleLights_.initialize(program_);
    campLights_.initialize(program_);
    groundHeight_ = glGetUniformLocation(program_, "uGroundHeight");
    surface_ = glGetUniformLocation(program_, "uSurface");
    emissive_ = glGetUniformLocation(program_, "uEmissive");
    lensTint_ = glGetUniformLocation(program_, "uLensTint");
    clearcoatRoughness_ = glGetUniformLocation(program_, "uClearcoatRoughness");
    thinLens_ = glGetUniformLocation(program_, "uThinLens");
    refractionIndex_ = glGetUniformLocation(program_, "uRefractionIndex");
    foliageTransmission_ = glGetUniformLocation(program_, "uFoliageTransmission");
    eye_ = glGetUniformLocation(program_, "uEye");
    groundPass_ = glGetUniformLocation(program_, "uGroundPass");
    course_ = glGetUniformLocation(program_, "uCourse");
    zoneTime_ = glGetUniformLocation(program_, "uZoneTime");
    zoneRoadLength_ = glGetUniformLocation(program_, "uZoneRoad");
    sharedStripUniform_ = glGetUniformLocation(program_, "uSharedStrip");
    poster_ = glGetUniformLocation(program_, "uPoster");
    trackProp_ = glGetUniformLocation(program_, "uTrackProp");
    detailedTrack_ = glGetUniformLocation(program_, "uDetailedTrack");
    ovalDimensions_ = glGetUniformLocation(program_, "uOvalDimensions");
    glUniform4fv(glGetUniformLocation(program_, "uAutobahnShape"), 1, glm::value_ptr(autobahnShape));
    autobahnOrigin_ = glGetUniformLocation(program_, "uAutobahnOrigin");
    menuLight_ = glGetUniformLocation(program_, "uMenuLight");
    night_ = glGetUniformLocation(program_, "uNight");
    sunDirection_ = glGetUniformLocation(program_, "uSunDirection");
    shadows_.initialize(program_, 0);
    menuSky_ = glGetUniformLocation(skyProgram_, "uMenu");
    menuTime_ = glGetUniformLocation(skyProgram_, "uTime");
    menuColor_ = glGetUniformLocation(skyProgram_, "uMenuColor");
    skyZone_ = glGetUniformLocation(skyProgram_, "uZone");
#ifndef __EMSCRIPTEN__
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
#endif
    glEnable(GL_DEPTH_TEST);
}

Renderer::~Renderer()
{
    glDeleteVertexArrays(1, &skyArray_);
    glDeleteTextures(1, &whiteTexture_);
    glDeleteTextures(static_cast<GLsizei>(reflectionEnvironments_.size()), reflectionEnvironments_.data());
    glDeleteProgram(skyProgram_);
    glDeleteProgram(program_);
}

GLuint Renderer::bakeReflectionEnvironment(bool night, bool zone, float range)
{
    const std::string code = std::string(skyLighting) + zoneCloudLighting + environmentFragment;
    const GLuint program = createShaderProgram(fullscreenVertex, code.c_str());
    const GLuint noise = post_.zoneCloudNoise();
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_3D, noise);
    glActiveTexture(GL_TEXTURE0);

    constexpr GLsizei size = 128;
    GLuint cubemap = 0;
    glGenTextures(1, &cubemap);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemap);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    for (int face = 0; face < 6; ++face) {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGB10_A2, size, size, 0,
                     GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, nullptr);
    }

    GLuint framebuffer = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, size, size);
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(skyArray_);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "uNoise"), 1);
    glUniform1i(glGetUniformLocation(program, "uNight"), night);
    glUniform1i(glGetUniformLocation(program, "uZone"), zone);
    glUniform1f(glGetUniformLocation(program, "uEnvironmentRange"), range);
    const glm::vec3 light = night ? moonDirection : sunDirection;
    glUniform3fv(glGetUniformLocation(program, "uSunDirection"), 1, glm::value_ptr(light));
    if (zone) {
        const glm::vec3 origin = zoneRoadAt(0.0f).center + up;
        glUniform3fv(glGetUniformLocation(program, "uZoneOrigin"), 1, glm::value_ptr(origin));
    }

    const GLint faceLocation = glGetUniformLocation(program, "uFace");
    bool complete = true;
    for (int face = 0; face < 6 && complete; ++face) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                               cubemap, 0);
        complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            glUniform1i(faceLocation, face);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_DEPTH_TEST);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteProgram(program);
    if (!complete) {
        glDeleteTextures(1, &cubemap);
        throw std::runtime_error("Could not create reflection cubemap framebuffer");
    }
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return cubemap;
}

void Renderer::draw(const MeshBuffer& mesh, const glm::mat4& model, bool night, bool braking,
                    GLuint instances, GLsizei count, const glm::vec3* paint) const
{
    glUniform1i(instanced_, instances != 0);
    glUniform1i(textured_, mesh.texture() != 0);
    glUniform2f(alphaMask_, mesh.alphaCutoff(), mesh.alphaFactor());
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, mesh.texture() ? mesh.texture() : whiteTexture_);
    glActiveTexture(GL_TEXTURE0);
    glUniformMatrix4fv(model_, 1, GL_FALSE, glm::value_ptr(model));
    const Surface& surface = mesh.surface();
    const glm::vec3 emission = surfaceEmission(surface, night, braking);
    glUniform1i(paint_, surface.paint);
    glUniform3fv(color_, 1, glm::value_ptr(surface.paint && paint ? *paint : surface.color));
    glUniform3fv(emissive_, 1, glm::value_ptr(emission));
    glUniform1f(lensTint_, surface.lensTint);
    glUniform1f(clearcoatRoughness_, surface.clearcoatRoughness);
    glUniform1i(thinLens_, surface.thinLens);
    glUniform1f(refractionIndex_, surface.refractionIndex);
    glUniform1f(foliageTransmission_, surface.foliageTransmission);
    glUniform4f(surface_, surface.metallic, surface.roughness, surface.clearcoat, surface.opacity);
    if (instances != 0) mesh.drawInstances(instances, count);
    else mesh.draw();
}

void Renderer::setGraphics(const GraphicsSettings& graphics)
{
    if (graphics.preset != graphics_.preset || graphics.lod != graphics_.lod) {
        const auto quality = sceneryQuality(graphics.preset, graphics.lod);
        camp_.reset();
        if (quality.shadowResolution != quality_.shadowResolution) {
            shadow_ = std::make_unique<SunShadow>(quality.shadowResolution);
        }
        quality_ = quality;
    }
    graphics_ = graphics;
}

void Renderer::render(const CarAsset& asset, const CarState& requestedCar, const ChaseCamera& camera,
                      TireEffects& effects, int width, int height, bool night, const SceneView& scene)
{
    const bool localMode = scene.localSession && scene.localSession->active;
    const bool split = localMode && scene.splitDriver >= 0;
    const int driver = split ? scene.splitDriver : 0;
    const CarState& primaryCar = localMode ? scene.localSession->players[driver] : requestedCar;
    const CarState* secondaryCar = localMode ? &scene.localSession->players[1-driver] : nullptr;
    const auto& secondAsset = scene.secondAsset ? *scene.secondAsset : asset;
    const auto& secondRenderer = scene.secondRenderer ? *scene.secondRenderer : *this;
    const bool pairPreview = localMode && scene.menu;
    // Keep legacy solo rendering on the same state reference used by the shared path.
    const CarState& car = primaryCar;
    const glm::mat4 identity(1.0f);
    const CampWorld* camp = scene.menu ? nullptr : scene.camp;
    const bool autobahn = !scene.menu && scene.course == Course::Autobahn;
    const bool zone = !scene.menu && scene.course == Course::MmorpZone;
    const bool drag = !scene.menu && scene.course == Course::DragStrip;
    const bool oval = !scene.menu && scene.course==Course::DustlineOval;
    const auto trackModel = glm::translate(identity,up*asset.groundHeight);
    if (drag && (dragMeshes_[0].empty() || sharedStrip_!=localMode)) {
        sharedStrip_ = localMode;
        for (auto& batch : dragMeshes_) batch.clear();
        TrackGeometry geometry;
        dragway::build([&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,unsigned color,int group) {
            geometry.quad(a,b,c,d,color,1.f,group);
        },sharedStrip_);
        if (posterMeshes_.empty()) {
            for (auto name : dragway::posters) {
                MeshPart face;
                face.baseColor=loadTrackPoster(assetDirectory_/name);
                const float aspect=float(face.baseColor->width)/face.baseColor->height;
                posterAspects_[posterMeshes_.size()]=aspect;
                const auto size=dragway::posterSize(aspect);
                const float w=size.x*.5f;
                const glm::vec3 n(0,0,1);
                face.vertices={{{-w,0,0},n,{0,1}},{{w,0,0},n,{1,1}},
                               {{w,size.y,0},n,{1,0}},{{-w,size.y,0},n,{0,0}}};
                face.indices={0,1,2,0,2,3};
                posterMeshes_.emplace_back(face);
            }
        }
        dragway::frames(geometry,posterAspects_);
        for (auto& [key,mesh] : geometry.batches) dragMeshes_[key.first].emplace_back(mesh);
    }
    if (oval && ovalMeshes_.empty()) {
        TrackGeometry geometry;
        geometry.oval();
        for (auto& entry : geometry.batches) ovalMeshes_.emplace_back(entry.second);
    }
    if (drag || oval) {
        TrackGeometry flags;
        trackFlags(scene.course,scene.time,[&](auto a,auto b,auto c,auto d,unsigned color) {
            flags.quad(a,b,c,d,color);
        });
        if (flagCourse_!=scene.course) {
            flagCourse_=scene.course;
            flagMeshes_.clear();
            for (const auto& batch : flags.batches) flagMeshes_.emplace_back(batch.second);
        } else {
            std::size_t i=0;
            for (const auto& batch : flags.batches) flagMeshes_[i++].streamVertices(batch.second);
        }
    }
    const auto groundModel = autobahn ? glm::translate(identity, {car.position.x, 0.0f, car.position.z}) : identity;
    const glm::vec3 lightDirection = drag ? glm::normalize(glm::vec3(-.58f,.73f,-.48f)) : zone ? zoneLightDirection :
        (camp ? (night ? moonDirection : campSunDirection) : sunDirection);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    glm::vec3 eye;
    glm::vec3 target;
    float fov;
    float localCameraDistance = 0.0f;
    if (pairPreview) {
        target = {0,asset.groundHeight+.64f,0};
        eye = target + glm::vec3(-11.9f,2.45f,0);
        fov = 32.5f;
    } else if (localMode && !split) {
        const LocalCameraFrame frame = localCameraFrame(*scene.localSession, aspect);
        localCameraDistance = frame.distance;
        const glm::vec3 orbit = forward(camera.yaw);
        const float pitch = 0.32f + camera.pitch;
        target = frame.target;
        eye = target - orbit * (frame.distance * std::cos(pitch)) + up * (frame.distance * std::sin(pitch));
        fov = frame.fov;
    } else {
        auto chase = camera;
        if (drag) chase.pitch = std::max(-.29f,chase.pitch-.136f);
        const auto view = chaseView(chase, car, asset.model, camp, zone, scene.menu, scene.titleDrift);
        eye = view.eye;
        target = view.target;
        fov = view.fov;
        if (drag) target.y += .51f;
    }
    float ghostFade = 0.f;
    if (split) {
        const auto separation = secondaryCar->position - car.position;
        const auto direction = forward(car.heading);
        const auto along = glm::dot(separation, direction);
        const auto sight = target - eye;
        const auto t = glm::clamp(glm::dot(secondaryCar->position-eye,sight)/glm::dot(sight,sight),0.f,1.f);
        const float gap = std::max(std::abs(along)-4.5f, glm::length(separation-along*direction)-2.f);
        const float obstruction = glm::distance(secondaryCar->position,eye+t*sight)-1.7f;
        ghostFade = .6875f * (1.f-glm::smoothstep(0.f,1.f,std::min(gap,obstruction)));
    }
    const glm::mat4 view = glm::lookAt(eye, target, up);
    constexpr float menuAspect = 1280.0f / 720.0f;
    if (camp) {
        if (!camp_ || camp_->course() != camp->course()) camp_ = std::make_unique<CampRender>(quality_, camp->course());
    } else if (scene.course != Course::DerelictCamp && scene.course != Course::Autobahn) {
        camp_.reset();
    }
    const float sceneViewDistance = drag ? 1250.f : camp ? camp_->quality().viewDistance : autobahn ? 1000.0f : 530.0f;
    const float viewDistance = localMode ? std::max(sceneViewDistance, localCameraDistance * 2.0f + 32.0f)
                                         : sceneViewDistance;
    const float nearPlane = viewDistance > 530.0f ? 0.14f : 0.05f;
    glm::mat4 projection = glm::perspective(glm::radians(fov), scene.menu ? menuAspect : aspect, nearPlane, viewDistance);
    if (scene.menu) {
        const float widthFit = std::min(1.0f, menuAspect / aspect);
        const float heightFit = std::min(1.0f, aspect / menuAspect);
        projection[0][0] *= widthFit;
        projection[1][1] *= heightFit;
        projection[2][0] = pairPreview ? 0.f : -0.43f * widthFit;
        projection[2][1] = (pairPreview ? -.44f : scene.titleDrift ? 0.10f : scene.garage ? -0.25f : -0.02f) * heightFit;
    }
    const glm::mat4 viewProjection = projection * view;
    if (camp) {
        camp_->update(*camp, car.position, eye, projection[1][1] * height * graphics_.resolutionScale() * 0.5f);
    }
    const CampLights streetlights = camp && night ? camp_->streetlights() : CampLights{};

    const glm::mat4 baseModel = vehicleTransform(asset, car, camp || zone);
    const glm::mat4 bodyModel = bodyTransform(asset, car, baseModel);
    const bool castLights = !scene.menu && (night || car.brakeLights);
    VehicleLights lamps;
    if (castLights) {
        lamps.direction = glm::normalize(glm::mat3(bodyModel) * glm::vec3(1.0f, -0.045f, 0.0f));
        for (std::size_t side = 0; side < asset.headlights.size(); ++side) {
            lamps.lamps[side] = {glm::vec3(bodyModel * glm::vec4(asset.headlights[side], 1.0f)), night ? 1.0f : 0.0f};
            lamps.lamps[side + 2] = {glm::vec3(bodyModel * glm::vec4(asset.taillights[side], 1.0f)),
                                   (night ? 0.30f : 0.0f) + (car.brakeLights ? (night ? 0.82f : 0.28f) : 0.0f)};
        }
    }
    struct VehiclePose {
        glm::mat4 body, reflection;
        std::array<glm::mat4,4> wheels, calipers;
        glm::vec3 paint;
    };
    const auto poseFor = [&](const CarAsset& spec, const CarState& state, const glm::mat4& base) {
        VehiclePose pose;
        pose.body = bodyTransform(spec, state, base);
        pose.reflection = glm::scale(pose.body, {1.f,1.f,-1.f});
        const glm::mat4 mirrorAxle = glm::scale(identity, {1.f,1.f,-1.f});
        for (std::size_t i = 0; i < spec.hubs.size(); ++i) {
            auto groundHub = spec.hubs[i];
            groundHub.y = spec.groundHeight + spec.wheelRadius;
            if (camp || zone) groundHub.y += state.wheels[i].groundTravel;
            const auto hub = glm::translate(base, groundHub);
            const auto steering = i < 2 ? glm::rotate(hub, frontWheelSteering(spec, i, state.steering), up) : hub;
            const auto roll = glm::rotate(identity, state.wheels[i].angle, axle);
            const auto facing = i % 2 ? glm::rotate(identity, pi, up) : identity;
            pose.wheels[i] = steering * roll * facing * spec.wheelTransform;
            pose.calipers[i] = steering * (i % 2 ? mirrorAxle : identity) * spec.wheelTransform;
        }
        const auto srgb = glm::vec3(glm::max(state.setup.paint, glm::ivec3(0))) / 255.f;
        pose.paint = glm::mix(srgb / 12.92f, glm::pow((srgb+.055f)/1.055f, glm::vec3(2.4f)),
                              glm::greaterThan(srgb,glm::vec3(.04045f)));
        return pose;
    };
    const auto primaryPose = poseFor(asset, car, baseModel);
    VehiclePose secondPose;
    if (secondaryCar) {
        // Each GLB can have its own hub height. Both cars sit on the same road plane.
        auto base = vehicleTransform(secondAsset,*secondaryCar,zone);
        if (!zone) base[3].y += asset.groundHeight - secondAsset.groundHeight;
        secondPose = poseFor(secondAsset,*secondaryCar,base);
    }
    const auto vehicles = [&](auto&& visit) {
        visit(*this, car, primaryPose);
        if (secondaryCar) visit(secondRenderer, *secondaryCar, secondPose);
    };
    const auto drawOpaque = [&](auto&& drawPart) {
        vehicles([&](const Renderer& meshes,const CarState& state,const VehiclePose& pose) {
            const auto part = [&](const MeshBuffer& mesh,const glm::mat4& model) {
                drawPart(mesh, model, state, pose);
            };
            for (const auto& mesh : meshes.body_) {
                if (mesh.surface().opacity < 1 || !state.setup.shows(mesh.carPart())) continue;
                part(mesh,pose.body);
                if (mesh.mirrorAcrossBody()) part(mesh,pose.reflection);
            }
            for (std::size_t i=0;i<pose.wheels.size();++i) {
                for (const auto& mesh : meshes.wheel_) part(mesh,pose.wheels[i]);
                for (const auto& mesh : meshes.caliper_) part(mesh,pose.calipers[i]);
            }
        });
    };

    std::array<glm::mat4, 3> zoneModels;
    glm::vec3 zoneParameters{0.0f};
    if (zone) {
        zoneParameters = {zoneRoad().back().distance, zoneRoadHalfWidth, scene.time};
        if (!zoneRoad_) zoneRoad_ = std::make_unique<MeshBuffer>(buildZoneRoad());
        if (scene.zoneCharacters && zoneCharacters_[0].empty()) {
            for (std::size_t i = 0; i < zoneCharacters_.size(); ++i) {
                for (const auto& part : (*scene.zoneCharacters)[i]) zoneCharacters_[i].emplace_back(part);
            }
        }
        constexpr std::array<glm::vec3, 3> anchors{{{102, 19, -14}, {204, 31, 126}, {-104, 24, 119}}};
        constexpr std::array<float, 3> scales{27, 25, 18};
        for (std::size_t i = 0; i < zoneModels.size(); ++i) {
            const float t = scene.time * (0.16f + 0.035f * static_cast<float>(i)) + i * 2.0f;
            const auto drift = glm::vec3(8.0f * std::sin(t), 4.5f * std::sin(t * 1.33f), 9.0f * std::cos(t));
            auto model = glm::translate(identity, anchors[i] + drift);
            model = glm::rotate(model, -1.75f + 0.54f * std::sin(t * 0.76f), up);
            model = glm::rotate(model, 0.28f * std::cos(t), glm::vec3(0, 0, 1));
            zoneModels[i] = glm::scale(model, glm::vec3(scales[i]));
        }
    }
    const auto visitZoneCharacters = [&](auto&& drawCharacter) {
        for (std::size_t i = 0; i < zoneModels.size(); ++i) {
            for (const auto& mesh : zoneCharacters_[i]) drawCharacter(mesh, zoneModels[i]);
        }
    };
    const auto drawZoneCharacters = [&](bool transparent) {
        visitZoneCharacters([&](const MeshBuffer& mesh, const glm::mat4& model) {
            const auto& surface = mesh.surface();
            if (surface.refractionIndex == 0.0f && (surface.opacity < 1.0f) == transparent) {
                draw(mesh, model, true, false);
            }
        });
    };
    const auto slim = camp ? camp->slimEncounter(car.position, scene.campSeconds) : std::nullopt;
    const auto visitSlim = [&](auto&& drawPart) {
        if (!slim) return;
        if (slimWalk_.front().empty()) {
            const auto poses = loadSlimWalk(slimWalkAsset_);
            for (std::size_t i = 0; i < poses.size(); ++i) {
                for (const auto& part : poses[i]) slimWalk_[i].emplace_back(part);
            }
        }
        const glm::mat3 axes(glm::cross(slim->up, slim->forward), slim->up, slim->forward);
        glm::mat4 model(axes);
        model[3] = glm::vec4(slim->position, 1.0f);
        const double loop = static_cast<double>(slimWalkFrameCount) / slimWalkFrameRate;
        const auto frame = static_cast<std::size_t>(std::fmod(slim->walkSeconds, loop) * slimWalkFrameRate);
        for (const auto& part : slimWalk_[frame % slimWalkFrameCount]) drawPart(part, model);
    };
    const bool zoneRefraction = zone && std::any_of(zoneCharacters_.begin(), zoneCharacters_.end(), [](const auto& parts) {
        return std::any_of(parts.begin(), parts.end(), [](const MeshBuffer& mesh) {
            return mesh.surface().refractionIndex > 0.0f;
        });
    });
    bool traced = false;
#ifdef RACING_DXR
    auto& tracer = pathTracers_[driver];
    if (graphics_.pathTracing && (!localMode || split) && !drag &&
        (!scene.menu || (scene.showCar && !scene.titleDrift))) {
        if (!tracer) tracer = PathTracer::acquire(driver == 1);
        if (tracer) {
            std::vector<PathInstance> instances;
            const auto add = [&](const MeshBuffer& part, const glm::mat4& transform, unsigned kind,
                                 unsigned movingSlot = 0, const CarState* state = nullptr,
                                 const VehiclePose* pose = nullptr) {
                if (!part.pathMesh()) return;
                const auto& surface = part.surface();
                const bool paint = surface.paint && pose && state->setup.paint.x >= 0;
                instances.push_back({&part.pathMesh(), transform, paint ? pose->paint : surface.color,
                    surfaceEmission(surface, night, state && state->brakeLights),
                    kind, movingSlot, ghostFade > 0 && state == secondaryCar});
            };
            vehicles([&](const Renderer& meshes, const CarState& state, const VehiclePose& pose) {
                // Distinct motion slots even when both players chose the same GLB.
                const unsigned base = &state == secondaryCar ? 4 : 0;
                const auto part = [&](const MeshBuffer& mesh, const glm::mat4& transform, unsigned slot) {
                    add(mesh,transform,0,base+slot,&state,&pose);
                };
                for (const auto& mesh : meshes.body_) {
                    if (!state.setup.shows(mesh.carPart())) continue;
                    part(mesh,pose.body,1);
                    if (mesh.mirrorAcrossBody()) part(mesh,pose.reflection,2);
                }
                for (unsigned i=0; i<pose.wheels.size(); ++i) {
                    for (const auto& mesh : meshes.wheel_) part(mesh,pose.wheels[i],i+1);
                    for (const auto& mesh : meshes.caliper_) part(mesh,pose.calipers[i],i+1);
                }
            });
            if (zone) {
                add(*zoneRoad_, identity, pathZoneRoad);
                visitZoneCharacters([&](const MeshBuffer& mesh, const glm::mat4& model) { add(mesh, model, 0, 1); });
            } else if (camp) {
                camp_->traceGeometry(*camp, add);
                visitSlim([&](const MeshBuffer& mesh, const glm::mat4& model) { add(mesh, model, 0, 1); });
            }
            else if (!scene.menu) add(ground_, groundModel, 1);
            if (oval) for (const auto& part : ovalMeshes_) add(part,trackModel,5);
            const auto sceneTag = static_cast<unsigned>(scene.course) +
                (static_cast<unsigned>(Course::MmorpZone) + 1u) * static_cast<unsigned>(asset.model);
            const PathView pathView{viewProjection, eye, lightDirection, lamps, streetlights,
                camp ? camp->origin() : glm::dvec2(0.0),
                {ovalStraightHalfLength, ovalTurnRadius, ovalRoadHalfWidth}, zoneParameters, viewDistance, sceneTag,
                scene.menu ? Course::TestGrid : scene.course, night, scene.menu,
                graphics_.pathSamples(), car.setup, 1.f-ghostFade,quality_.detailedTrack};
            const float renderScale = graphics_.resolutionScale();
            traced = tracer->trace(pathView, instances, std::max(1, static_cast<int>(width * renderScale)),
                                        std::max(1, static_cast<int>(height * renderScale)));
        }
    } else if (tracer) {
        tracer->resetHistory();
    }
    pathTracingActive_ = traced;
#endif

    const bool nightEnvironment = night && !scene.menu && !zone;
    const std::size_t environmentIndex = zone ? 2 : nightEnvironment ? 1 : 0;
    constexpr std::array<float, 3> environmentRanges{3.0f, 0.25f, 2.0f};
    const float environmentRange = environmentRanges[environmentIndex];
    auto& environment = reflectionEnvironments_[environmentIndex];
    if (environment == 0) environment = bakeReflectionEnvironment(nightEnvironment, zone, environmentRange);

    SceneShadows lighting;
    lighting.nearDepth = shadow_->depthTexture();
    if ((!night || camp) && !scene.menu) {
        const auto cast = [&](SunShadow& map, float extent, bool distant) {
            const auto matrix = map.begin(car.position, lightDirection, extent);
            const auto drawDepth = [&](const MeshBuffer& part, const glm::mat4& model) {
                map.setModel(model);
                map.setMask(part.texture() ? part.texture() : whiteTexture_, part.alphaCutoff(), part.alphaFactor());
                part.draw();
            };
            drawOpaque([&](const MeshBuffer& mesh, const glm::mat4& model, const CarState& state, const VehiclePose&) {
                if (&state != secondaryCar || ghostFade == 0) drawDepth(mesh, model);
            });
            if (oval || drag) for (const auto& part : flagMeshes_) drawDepth(part,trackModel);
            if (oval) for (const auto& part : ovalMeshes_) drawDepth(part,trackModel);
            if (drag) for (const auto& part : dragMeshes_[0]) drawDepth(part,trackModel);
            if (camp) {
                visitSlim(drawDepth);
                camp_->drawSurfaces(*camp, matrix, [&](const MeshBuffer& mesh, const glm::mat4& model, bool) {
                    drawDepth(mesh, model);
                });
                map.setModel(identity);
                map.setInstanced(true);
                camp_->drawShadowProps(distant, [&](const MeshBuffer& prop, GLuint buffer, GLsizei count) {
                    map.setMask(prop.texture() ? prop.texture() : whiteTexture_, prop.alphaCutoff(), prop.alphaFactor());
                    prop.drawInstances(buffer, count);
                });
            }
            map.end();
            return matrix;
        };
        lighting.nearMatrix = cast(*shadow_, drag ? 42.f : camp ? camp_->quality().shadowExtent : 12.0f, false);
        if (camp) {
            if (auto* distant = camp_->distantShadow()) {
                lighting.distantMatrix = cast(*distant, camp_->quality().distantShadowExtent, true);
                lighting.distantDepth = distant->depthTexture();
            }
        }
    }

    post_.begin(width, height, graphics_.resolutionScale());
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(skyProgram_);
    const glm::mat4 clipToSky = glm::inverse(projection * glm::mat4(glm::mat3(view)));
    glUniformMatrix4fv(skyClipToWorld_, 1, GL_FALSE, glm::value_ptr(clipToSky));
    glUniform1i(skyNight_, night ? GL_TRUE : GL_FALSE);
    glUniform1i(skyCamp_, camp != nullptr);
    glUniform1i(skyZone_, zone);
    glUniform1i(menuSky_, scene.menu ? GL_TRUE : GL_FALSE);
    glUniform1f(menuTime_, scene.time);
    glUniform1f(menuColor_, scene.menuColor);
    glUniform3fv(skySunDirection_, 1, glm::value_ptr(lightDirection));
    glBindVertexArray(skyArray_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
    if (scene.menu && !scene.showCar) {
        post_.present(glm::vec3(0.0f), 0.0f, scene.ripple, scene.menu, graphics_.bloom);
        return;
    }

    glUseProgram(program_);
    shadows_.bind(lighting);
    vehicleLights_.bind(lamps);
    campLights_.bind(streetlights);
    glUniform1i(receivesVehicleLights_, castLights);
    glUniform1i(sceneReflections_, GL_FALSE);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, whiteTexture_);
    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_CUBE_MAP, environment);
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(environmentRange_, environmentRange);
    glUniform1i(night_, night ? GL_TRUE : GL_FALSE);
    glUniform1i(menuLight_, scene.menu ? GL_TRUE : GL_FALSE);
    glUniform1i(campGround_, GL_FALSE);
    const Course shaderCourse = scene.menu ? Course::TestGrid : scene.course;
    glUniform1i(course_, static_cast<int>(shaderCourse));
    glUniform1i(sharedStripUniform_,drag && localMode);
    glUniform1i(detailedTrack_,quality_.detailedTrack);
    glUniform3f(ovalDimensions_, ovalStraightHalfLength, ovalTurnRadius, ovalRoadHalfWidth);
    const glm::dvec2 origin = autobahn && camp ? camp->origin() : glm::dvec2(0.0);
    glUniform2f(autobahnOrigin_, static_cast<float>(std::remainder(origin.x, autobahnRepeat)), static_cast<float>(origin.y));
    glUniform1f(groundHeight_, asset.groundHeight);
    glUniform3fv(sunDirection_, 1, glm::value_ptr(lightDirection));
    glUniform3fv(eye_, 1, glm::value_ptr(eye));
    glUniformMatrix4fv(viewProjection_, 1, GL_FALSE, glm::value_ptr(viewProjection));

    const auto drawGrass = [&] {
        const auto& outlets = car.setup.isDiesel() ? asset.dieselExhaust : asset.gasolineExhaust;
        const float rpmFraction = (car.rpm - idleRpm) / (engineSpec(asset.model, car.setup.engine).torqueCurve.back().rpm - idleRpm);
        const float exhaustFlow = electricOnly(asset.model, car) ? 0.0f : isTurbine(asset.model, car.setup.engine)
            ? car.turbineExhaustFlow()
            : car.engineLoad * glm::smoothstep(0.08f, 0.8f, rpmFraction);
        camp_->grass().draw(viewProjection, lighting, lamps, streetlights, lightDirection, eye, camp->origin(), scene.time, night,
                           outlets, bodyModel, exhaustFlow);
        glUseProgram(program_);
    };
    if (camp) {
        glUniform1i(groundPass_, GL_FALSE);
        camp_->drawSurfaces(*camp, viewProjection, [&](const MeshBuffer& part, const glm::mat4& model, bool ground) {
            glUniform1i(campGround_, ground);
            draw(part, model, night, false);
        });
        if (!traced) effects.renderMarks(viewProjection);
        glUseProgram(program_);
        glUniform1i(campGround_, GL_FALSE);
        camp_->drawProps([&](const MeshBuffer& prop, GLuint buffer, GLsizei count) {
            draw(prop, identity, night, false, buffer, count);
        });
        visitSlim([&](const MeshBuffer& part, const glm::mat4& model) {
            draw(part, model, night, false);
        });
        if (!traced) drawGrass();
    } else if (zone) {
        glUniform1i(groundPass_, GL_TRUE);
        glUniform2f(zoneRoadLength_, zoneParameters.x, zoneParameters.y);
        glUniform1f(zoneTime_, zoneParameters.z);
        draw(*zoneRoad_, identity, night, false);
        if (!traced) effects.renderMarks(viewProjection);
        glUseProgram(program_);
        glUniform1i(groundPass_, GL_FALSE);
        glUniform1i(receivesVehicleLights_, GL_FALSE);
        drawZoneCharacters(false);
    } else if (!scene.menu) {
        glUniform1i(groundPass_, GL_TRUE);
        draw(ground_, groundModel, night, false);
        if (oval || drag) glUniform1i(trackProp_,GL_TRUE);
        if (oval) {
            glUniform1i(groundPass_,GL_FALSE);
            for (const auto& part : ovalMeshes_) draw(part,trackModel,night,false);
        }
        if (drag) {
            glUniform1i(groundPass_, GL_FALSE);
            for (const auto& part : dragMeshes_[0]) draw(part,trackModel,night,false);
            glUniform1i(poster_,GL_TRUE);
            dragway::boards([&](unsigned index,const glm::mat4& pose) {
                draw(posterMeshes_[index],trackModel*pose,night,false);
            });
            glUniform1i(poster_,GL_FALSE);
            if (scene.dragSignal >= 1 && scene.dragSignal <= 5)
                for (const auto& part : dragMeshes_[scene.dragSignal]) draw(part,trackModel,night,false);
        }
        if (oval || drag) {
            glUniform1i(trackProp_,GL_FALSE);
            if (!traced) for (const auto& part : flagMeshes_) draw(part,trackModel,night,false);
        }
        if (!traced) {
            effects.renderMarks(viewProjection);
            if (scene.secondEffects) scene.secondEffects->renderMarks(viewProjection);
        }
        glUseProgram(program_);
    } else if (pairPreview) {
        effects.renderContactShadow(asset, car, viewProjection);
        effects.renderContactShadow(secondAsset, *secondaryCar, viewProjection);
        glUseProgram(program_);
    } else if (scene.titleDrift) {
        effects.renderContactShadow(asset, car, viewProjection);
        effects.renderMarks(viewProjection, 100);
        glUseProgram(program_);
    }
    glUniform1i(groundPass_, GL_FALSE);
    glUniform1i(receivesVehicleLights_, GL_FALSE);

    if (!scene.menu && (graphics_.reflections || zoneRefraction) && !traced) {
        const float logRange = std::log2(1.0f + viewDistance);
        const auto texture = post_.captureReflections(projection, logRange);
        glUseProgram(program_);
        shadows_.bind(lighting);
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, texture);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(sceneReflections_, graphics_.reflections);
        glUniform1f(reflectionLogRange_, logRange);
    }

    drawOpaque([&](const MeshBuffer& mesh, const glm::mat4& model, const CarState& state, const VehiclePose& pose) {
        if (ghostFade > 0 && &state == secondaryCar) glUniform1f(ghostFade_,ghostFade);
        draw(mesh, model, night, state.brakeLights, 0, 0, state.setup.paint.x >= 0 ? &pose.paint : nullptr);
    });

    if (ghostFade > 0) glUniform1f(ghostFade_,0.f);
    const auto drawGlass = [&]() {
        if (zone) drawZoneCharacters(true);
        vehicles([&](const Renderer& meshes,const CarState& state,const VehiclePose& pose) {
            if (ghostFade > 0 && &state == secondaryCar) glUniform1f(ghostFade_,ghostFade);
            for (const auto& mesh : meshes.body_) {
                if (mesh.surface().opacity >= 1 || !state.setup.shows(mesh.carPart())) continue;
                draw(mesh,pose.body,night,state.brakeLights);
                if (mesh.mirrorAcrossBody()) {
                    glFrontFace(GL_CW);
                    draw(mesh,pose.reflection,night,state.brakeLights);
                    glFrontFace(GL_CCW);
                }
            }
        });
        if (ghostFade > 0) glUniform1f(ghostFade_,0.f);
    };

#ifdef RACING_DXR
    if (traced) {
        tracer->composite();
        // Keep the moving fabric depth-tested without rebuilding a DXR mesh every frame.
        if (oval) {
            glUseProgram(program_);
            for (const auto& part : flagMeshes_) draw(part,trackModel,night,false);
        }
        if (!scene.menu) effects.renderMarks(viewProjection);
        if (camp) drawGrass();
    } else
#endif
    {
        glEnable(GL_CULL_FACE);
        if (zoneRefraction) {
            glCullFace(GL_BACK);
            visitZoneCharacters([&](const MeshBuffer& mesh, const glm::mat4& model) {
                if (mesh.surface().refractionIndex > 0.0f) draw(mesh, model, true, false);
            });
        }
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glCullFace(GL_FRONT);
        drawGlass();
        glCullFace(GL_BACK);
        drawGlass();
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
    }

    glm::vec4 jetScreen(0.0f);
    if (!scene.menu || scene.titleDrift) {
        effects.renderSmoke(viewProjection, view, eye, night);
        jetScreen = effects.renderJet(asset, car, bodyModel, viewProjection, eye, night);
        if (secondaryCar && scene.secondEffects && ghostFade == 0) {
            scene.secondEffects->renderSmoke(viewProjection,view,eye,night);
            auto jet = scene.secondEffects->renderJet(secondAsset,*secondaryCar,secondPose.body,viewProjection,eye,night);
            if (jet.w > jetScreen.w) jetScreen = jet;
        }
    }
    if (camp && !autobahn) {
        const auto& quality = camp_->quality();
        post_.renderCampFog(glm::inverse(viewProjection), eye, lighting, streetlights, lightDirection, camp->origin(), car.position.y,
                            scene.time, night, quality.fogScale, quality.fogSteps, viewDistance);
    } else if (zone) {
        const float scale = std::clamp(quality_.fogScale, 0.25f, 0.62f);
        const int steps = std::clamp(quality_.fogSteps + 8, 26, 56);
        post_.renderZoneClouds(glm::inverse(viewProjection), eye, scene.time, scale, steps);
    }
    const glm::vec4 projectedSun = viewProjection * glm::vec4(lightDirection, 0.0f);
    glm::vec3 sunScreen(0.0f);
    if (!night && !scene.menu && projectedSun.w > 0.0f) {
        sunScreen = glm::vec3(glm::vec2(projectedSun) * (0.5f / projectedSun.w) + 0.5f, 1.0f);
    }
    post_.present(sunScreen, camera.speedEffect, scene.ripple, scene.menu, graphics_.bloom,
                  graphics_.bloom ? jetScreen : glm::vec4(0.0f), scene.outputY);
}
