#pragma once

inline constexpr const char* zoneCloudLighting = R"glsl(
uniform highp sampler3D uNoise;

float field(vec3 p) {
    return texture(uNoise, p).r;
}

vec4 marchZoneClouds(vec3 eye, vec3 ray, float limit, float time, int steps, float jitter) {
    const vec3 violet = vec3(0.25, 0.048, 0.67);
    const vec3 blue = vec3(0.040, 0.17, 0.54);
    const vec3 jade = vec3(0.025, 0.63, 0.46);
    const vec3 lime = vec3(0.49, 0.85, 0.11);
    const vec3 orchid = vec3(0.48, 0.081, 0.31);
    vec3 glow = vec3(0.0);
    float transmittance = 1.0;
    float last = 0.0;
    for (int i = 0; i < 56; ++i) {
        if (i >= steps || transmittance < 0.015) break;
        float fraction = float(i + 1) / float(steps);
        float next = limit * fraction * (0.30 + 0.70 * fraction);
        vec3 p = eye + ray * mix(last, next, 0.37 + jitter * 0.26);
        float drift = time * 0.65;
        vec3 q = p - vec3(68.0, 0.0, 79.0);
        float twist = 0.43 * sin(q.y * 0.015 + length(q.xz) * 0.009);
        q.xz = mat2(cos(twist), -sin(twist), sin(twist), cos(twist)) * q.xz;
        vec3 space = vec3(q.x - drift, p.y * 1.42, q.z + drift * 0.55) * 0.00069;
        float coarse = field(space);
        float medium = field(space * 2.17 + vec3(0.17, 0.46, 0.30));
        float fine = field(space * 4.26 + vec3(0.71, 0.17, 0.44));
        float shape = 0.54 * coarse + 0.30 * medium + 0.16 * fine;
        float trough = 1.0 - smoothstep(7.0, 24.0, abs(p.y + 27.0 - 24.0 * (coarse - 0.5)));
        float canopy = 1.0 - smoothstep(8.0, 33.0, abs(p.y - 51.0 + 36.0 * (medium - 0.5)));
        float outer = smoothstep(110.0, 217.0, length(q.xz)) *
                      (1.0 - smoothstep(12.0, 89.0, abs(p.y - 18.0)));
        float cloud = smoothstep(0.46, 0.66, shape) * (trough * 0.24 + canopy * 0.17 + outer * 0.13);
        float mist = (0.00038 + 0.0021 * smoothstep(0.23, 0.76, medium)) *
                     exp(-abs(p.y + 6.0 - 32.0 * (coarse - 0.5)) * 0.049);
        float tint = 0.5 + 0.5 * sin(q.x * 0.023 + q.z * 0.012 + p.y * 0.031 + coarse * 2.3 + 0.6);
        vec3 cloudColor = mix(blue, violet, smoothstep(0.13, 0.49, tint));
        cloudColor = mix(cloudColor, jade, smoothstep(0.54, 0.81, tint));
        cloudColor = mix(cloudColor, lime, smoothstep(0.87, 0.997, tint) * smoothstep(0.34, 0.63, medium));
        const vec3 sunward = vec3(0.010, 0.014, 0.007);
        float densityAhead = 0.54 * field(space + sunward) +
                             0.30 * field((space + sunward) * 2.17 + vec3(0.17, 0.46, 0.30)) + 0.16 * fine;
        float light = clamp(0.26 + 5.0 * (shape - densityAhead), 0.07, 1.13);
        float cavity = exp(-length((p - vec3(176.0, 49.0, 104.0)) * vec3(0.012, 0.019, 0.013)));
        cloudColor = cloudColor * light + cavity * cavity * vec3(0.42, 0.50, 0.34);
        vec3 mistColor = mix(mix(orchid, blue, smoothstep(0.13, 0.51, tint)),
                             vec3(0.055, 0.43, 0.31), smoothstep(0.55, 0.93, tint));
        float density = cloud + mist;
        float visibility = exp(-density * (next - last));
        glow += transmittance * (1.0 - visibility) * (cloudColor * cloud + mistColor * mist) / max(0.00001, density);
        transmittance *= visibility;
        last = next;
    }
    return vec4(glow, transmittance);
}
)glsl";

inline constexpr const char* zoneCloudFragment = R"glsl(
in vec2 clipPosition;
uniform mat4 uClipToWorld;
uniform sampler2D uDepth;
uniform vec3 uEye;
uniform float uTime;
uniform int uSteps;
out vec4 pixelColor;

void main() {
    vec2 uv = clipPosition * 0.5 + 0.5;
    float depth = texture(uDepth, uv).r;
    vec4 world = uClipToWorld * vec4(clipPosition, depth * 2.0 - 1.0, 1.0);
    vec3 delta = world.xyz / world.w - uEye;
    float distanceToScene = length(delta);
    vec3 ray = delta / max(distanceToScene, 0.001);
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    pixelColor = marchZoneClouds(uEye, ray, min(distanceToScene, 490.0), uTime, uSteps, jitter);
}
)glsl";
