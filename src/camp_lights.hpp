#pragma once

#include "graphics.hpp"

#include <array>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

inline constexpr std::size_t campLightCount = 4;
using CampLights = std::array<glm::vec4, campLightCount>;

class CampLightUniforms {
public:
    void initialize(GLuint program) { lights_ = glGetUniformLocation(program, "uCampLights[0]"); }

    void bind(const CampLights& lamps) const
    {
        glUniform4fv(lights_, static_cast<GLsizei>(lamps.size()), glm::value_ptr(lamps.front()));
    }

private:
    GLint lights_ = -1;
};

inline constexpr const char* campLightingGlsl = R"glsl(
uniform vec4 uCampLights[4];
const vec3 campLampColor = vec3(1.0, 0.70, 0.36);

vec3 campLighting(vec3 point, vec3 normal, bool scatter) {
    if (uCampLights[0].w == 0.0) return vec3(0.0);
    vec3 color = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        vec4 lamp = uCampLights[i];
        if (lamp.w == 0.0) break;
        vec3 offset = lamp.xyz - point;
        float distanceSquared = dot(offset, offset);
        if (distanceSquared >= 729.0) continue;
        float range = sqrt(max(0.01, distanceSquared));
        vec3 incoming = offset / range;
        float cone = smoothstep(0.20, 0.72, incoming.y);
        float reach = 1.0 - smoothstep(14.0, 27.0, range);
        float facing = scatter ? 0.43 : max(0.0, dot(normal, incoming));
        color += campLampColor * (lamp.w * cone * reach * facing / (1.0 + distanceSquared * 0.11));
    }
    return color;
}
)glsl";
