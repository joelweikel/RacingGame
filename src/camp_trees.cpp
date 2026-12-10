#include "camp_trees.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace {

constexpr float pi = 3.14159265f;
constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
constexpr int leafColors = 4;
constexpr int bladeSize = 64;
constexpr int spraySize = 128;
constexpr glm::vec3 greens[leafColors]{
    {71, 108, 46}, {104, 138, 61}, {126, 146, 60}, {84, 121, 62},
};

class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed) {}

    float between(float low, float high)
    {
        state_ = state_ * 1664525u + 1013904223u;
        return glm::mix(low, high, static_cast<float>(state_ >> 8) * (1.0f / 16777216.0f));
    }

    glm::vec3 sphere()
    {
        const float y = between(-1.0f, 1.0f);
        const float angle = between(0.0f, 2.0f * pi);
        const float radius = std::sqrt(1.0f - y * y);
        return {radius * std::cos(angle), y, radius * std::sin(angle)};
    }

private:
    std::uint32_t state_;
};

std::shared_ptr<MeshPart::Image> image(int width, int height)
{
    auto result = std::make_shared<MeshPart::Image>();
    result->width = width;
    result->height = height;
    result->rgba.resize(4 * width * height);
    return result;
}

void pixel(MeshPart::Image& texture, int x, int y, glm::vec3 color, float alpha = 1.0f)
{
    auto* target = texture.rgba.data() + 4 * (y * texture.width + x);
    for (int i = 0; i < 3; ++i) target[i] = static_cast<unsigned char>(std::clamp(color[i], 0.0f, 255.0f));
    target[3] = static_cast<unsigned char>(255.0f * alpha);
}

glm::vec3 leafColor(int tone, float u, float t)
{
    const float across = std::abs(u - 0.5f);
    const float midrib = 1.0f - glm::smoothstep(0.008f, 0.035f, across);
    const float branchVein = 1.0f - glm::smoothstep(0.035f, 0.15f,
        std::abs(glm::fract(t * 9.0f - across * 2.4f) - 0.5f));
    const float mottle = std::sin(u * 31.0f + t * 17.0f) * std::sin(t * 37.0f - u * 15.0f);
    const float brightness = 0.83f + 0.20f * t + 0.05f * mottle - 0.13f * across;
    return greens[tone] * brightness + glm::vec3(40, 34, 15) * (0.70f * midrib + 0.27f * branchVein);
}

std::shared_ptr<const MeshPart::Image> bladeTexture()
{
    auto texture = image(leafColors * bladeSize, bladeSize);
    for (int tone = 0; tone < leafColors; ++tone) {
        for (int y = 0; y < bladeSize; ++y) {
            for (int x = 0; x < bladeSize; ++x) {
                pixel(*texture, tone * bladeSize + x, y,
                      leafColor(tone, x / float(bladeSize - 1), y / float(bladeSize - 1)));
            }
        }
    }
    return texture;
}

std::shared_ptr<const MeshPart::Image> barkTexture()
{
    auto texture = image(128, 128);
    Random random(8036u);
    for (int y = 0; y < texture->height; ++y) {
        for (int x = 0; x < texture->width; ++x) {
            const float u = 2.0f * pi * x / texture->width;
            const float v = 2.0f * pi * y / texture->height;
            const float warp = 0.40f * std::sin(2.0f * v + 3.0f * u) + 0.27f * std::sin(v - 7.0f * u);
            const float split = glm::smoothstep(0.65f, 0.99f, std::sin(19.0f * u + warp));
            const float ridges = 7.0f * std::sin(33.0f * u + warp) + 5.0f * std::sin(9.0f * u - v);
            const float grain = ridges - 28.0f * split + random.between(-10.0f, 10.0f);
            const float moss = std::max(0.0f, std::sin(5.0f * u + v) * std::cos(3.0f * u - v));
            pixel(*texture, x, y, glm::vec3(102, 86, 69) + grain + moss * glm::vec3(-6, 10, -6));
        }
    }
    return texture;
}

float bladeWidth(float t)
{
    return std::pow(std::max(0.0f, std::sin(pi * t)), 0.80f) * (1.12f - 0.25f * t);
}

glm::vec2 atlasUv(int cell, int size, glm::vec2 uv)
{
    const auto sample = glm::vec2(cell * size, 0) + 0.5f + uv * static_cast<float>(size - 1);
    return sample / glm::vec2(leafColors * size, size);
}

std::shared_ptr<const MeshPart::Image> sprayTexture()
{
    auto texture = image(leafColors * spraySize, spraySize);
    for (int cell = 0; cell < leafColors; ++cell) {
        Random random(9103u + cell * 2017u);
        for (int y = 0; y < spraySize; ++y) {
            for (int x = 0; x < spraySize; ++x) pixel(*texture, cell * spraySize + x, y, greens[cell], 0.0f);
        }
        // Stamp overlapping leaves into a spray with open space between blades and ragged edges.
        for (int i = 0; i < 130; ++i) {
            const float angle = random.between(0.0f, 2.0f * pi);
            const float radius = 0.82f * std::sqrt(random.between(0.0f, 1.0f));
            const glm::vec2 center = radius * glm::vec2(std::cos(angle), std::sin(angle));
            const float heading = angle + random.between(-1.65f, 1.65f);
            const glm::vec2 axis{std::cos(heading), std::sin(heading)};
            const glm::vec2 side{-axis.y, axis.x};
            const float length = random.between(0.15f, 0.31f);
            const float width = length * random.between(0.22f, 0.35f);
            const int tone = static_cast<int>(random.between(0.0f, static_cast<float>(leafColors)));
            const auto toPixel = [](float p) {
                return std::clamp(static_cast<int>((p * 0.5f + 0.5f) * spraySize), 0, spraySize - 1);
            };
            const float extent = length * 0.5f + width;
            for (int y = toPixel(center.y - extent); y <= toPixel(center.y + extent); ++y) {
                for (int x = toPixel(center.x - extent); x <= toPixel(center.x + extent); ++x) {
                    const glm::vec2 delta = (glm::vec2(x, y) + 0.5f) * (2.0f / spraySize) - 1.0f - center;
                    const float t = 0.5f + glm::dot(delta, axis) / length;
                    const float u = 0.5f + 0.5f * glm::dot(delta, side) / width;
                    if (t > 0.0f && t < 1.0f && std::abs(u - 0.5f) * 2.0f < bladeWidth(t)) {
                        pixel(*texture, cell * spraySize + x, y, leafColor(tone, u, t));
                    }
                }
            }
        }
    }
    return texture;
}

struct Knot {
    glm::vec3 center;
    float radius;
};

void tube(MeshPart& mesh, int sides, std::initializer_list<Knot> knots, float flare = 0.0f)
{
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto* start = knots.begin();
    const auto* last = knots.end() - 1;
    const glm::vec3 guide = std::abs(glm::normalize(last->center - start->center).y) > 0.88f
        ? glm::vec3(1, 0, 0) : up;
    float travel = 0.0f;
    for (auto* knot = start; knot <= last; ++knot) {
        const auto before = knot == start ? knot : knot - 1;
        const auto after = knot == last ? knot : knot + 1;
        travel += glm::length(knot->center - before->center);
        const glm::vec3 tangent = glm::normalize(after->center - before->center);
        const glm::vec3 x = glm::normalize(glm::cross(tangent, guide));
        const glm::vec3 z = glm::cross(tangent, x);
        for (int side = 0; side <= sides; ++side) {
            const float u = side / static_cast<float>(sides);
            const float a = 2.0f * pi * u;
            const glm::vec3 normal = x * std::cos(a) + z * std::sin(a);
            const float ridge = 1.0f + 0.10f * std::cos(5.0f * a) +
                (knot == start ? flare * std::pow(std::abs(std::cos(3.0f * a)), 5.0f) : 0.0f);
            mesh.vertices.push_back({knot->center + normal * knot->radius * ridge, normal,
                                     {u, travel / std::max(0.06f, start->radius * 5.0f)}});
            if (knot == start || side == sides) continue;
            const auto c = first + static_cast<std::uint32_t>((knot - start) * (sides + 1) + side);
            const auto b = c - (sides + 1);
            mesh.indices.insert(mesh.indices.end(), {b, b + 1, c, b + 1, c + 1, c});
        }
    }
}

struct Crown {
    glm::vec3 center;
    glm::vec3 radius;
    float angle;
};

void blade(MeshPart& mesh, glm::vec3 center, glm::vec3 direction, float length, float width, int tone, float curl)
{
    const glm::vec3 lateral = glm::normalize(glm::cross(up, direction));
    const glm::vec3 normal = glm::cross(direction, lateral);
    const auto start = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto point = [&](float t, float edge) {
        const float span = bladeWidth(t) * edge;
        const glm::vec3 p = center + direction * (t - 0.5f) * length + lateral * span * width +
                            normal * length * (curl * (t - 0.32f) * t - 0.10f * std::abs(span));
        const glm::vec3 n = glm::normalize(normal - direction * (curl * (2.0f * t - 0.32f)) + lateral * (0.22f * edge));
        mesh.vertices.push_back({p, n, atlasUv(tone, bladeSize, {0.5f + 0.48f * span, t})});
    };
    point(0.0f, 0.0f);
    for (const float t : {0.29f, 0.65f}) {
        point(t, -1.0f);
        point(t, 0.0f);
        point(t, 1.0f);
    }
    point(1.0f, 0.0f);
    for (const unsigned index : {0u, 2u, 1u, 0u, 3u, 2u, 1u, 2u, 4u, 2u, 5u, 4u,
                                  2u, 3u, 5u, 3u, 6u, 5u, 4u, 5u, 7u, 5u, 6u, 7u}) {
        mesh.indices.push_back(start + index);
    }
}

void spray(MeshPart& mesh, const Crown& crown, int cell, float angle, float tilt)
{
    const glm::vec3 right{std::cos(angle), 0.0f, std::sin(angle)};
    const glm::vec3 vertical = glm::normalize(up + tilt * glm::cross(up, right));
    const glm::vec3 x = right * crown.radius;
    const glm::vec3 y = vertical * crown.radius;
    const glm::vec3 normal = glm::normalize(glm::cross(x, y));
    const auto i = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {
        {crown.center - x - y, normal, atlasUv(cell, spraySize, {0, 0})},
        {crown.center + x - y, normal, atlasUv(cell, spraySize, {1, 0})},
        {crown.center + x + y, normal, atlasUv(cell, spraySize, {1, 1})},
        {crown.center - x + y, normal, atlasUv(cell, spraySize, {0, 1})},
    });
    mesh.indices.insert(mesh.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
}

} // namespace

CampTreeMeshes buildCampTrees(std::size_t firstLod)
{
    CampTreeMeshes trees;
    const auto bark = barkTexture();
    const auto sprays = sprayTexture();
    const auto blades = firstLod == 0 ? bladeTexture() : nullptr;
    for (std::size_t variant = 0; variant < trees.size(); ++variant) {
        auto& levels = trees[variant];
        Random growth(126761u + static_cast<std::uint32_t>(variant) * 27893u);
        Random leaves(98953u + static_cast<std::uint32_t>(variant) * 2371u);
        const float trunkRadius = growth.between(0.023f, 0.037f);
        const float spread = growth.between(0.85f, 1.18f);
        const float phase = growth.between(0.0f, 2.0f * pi);
        const glm::vec3 lean{growth.between(-0.12f, 0.12f), 0.0f, growth.between(-0.12f, 0.12f)};
        const auto stem = [&](float y) {
            return glm::vec3(0.024f * std::sin(y * 9.0f + phase) - 0.024f * std::sin(phase), y,
                             0.026f * std::sin(y * 6.0f)) + lean * (y * y);
        };
        for (std::size_t lod = firstLod; lod < levels.size(); ++lod) {
            auto& mesh = levels[lod];
            mesh.bark.baseColor = bark;
            mesh.bark.surface.color = glm::vec3(0.90f, 0.87f, 0.82f);
            mesh.bark.surface.roughness = 0.91f;
            mesh.foliage.baseColor = lod == 0 ? blades : sprays;
            mesh.foliage.alphaCutoff = lod == 0 ? -1.0f : (lod == 1 ? 0.43f : 0.30f);
            mesh.foliage.surface.color = glm::vec3(0.92f, 0.91f + 0.025f * variant, 0.79f + 0.035f * variant);
            mesh.foliage.surface.roughness = 0.54f;
            mesh.foliage.surface.clearcoat = lod == 0 ? 0.22f : 0.0f;
            mesh.foliage.surface.clearcoatRoughness = 0.30f;
            mesh.foliage.surface.foliageTransmission = lod == 0 ? 0.38f : 0.30f;
            tube(mesh.bark, lod == 0 ? 13 : lod == 1 ? 7 : 5, {
                {{0, -0.035f, 0}, trunkRadius * 1.6f}, {stem(0.05f), trunkRadius},
                {stem(0.25f), trunkRadius * 0.81f}, {stem(0.49f), trunkRadius * 0.55f},
                {stem(0.71f), trunkRadius * 0.33f}, {stem(0.92f), 0.0015f},
            }, 0.59f);
        }
        const auto crown = [&](const Crown& cluster, int index) {
            const int cell = index % leafColors;
            if (firstLod == 0) {
                for (int i = 0; i < 104; ++i) {
                    const glm::vec3 ray = leaves.sphere();
                    const float depth = std::cbrt(leaves.between(0.0f, 1.0f)) * 0.87f;
                    const glm::vec3 position = cluster.center + cluster.radius * ray * depth;
                    const float angle = std::atan2(ray.z, ray.x) + leaves.between(-1.3f, 1.3f);
                    const glm::vec3 direction = glm::normalize(glm::vec3(
                        std::cos(angle), leaves.between(-0.95f, 0.82f), std::sin(angle)));
                    const float length = leaves.between(0.029f, 0.060f);
                    const float width = length * leaves.between(0.22f, 0.33f);
                    const int tone = static_cast<int>(leaves.between(0.0f, static_cast<float>(leafColors)));
                    blade(levels[0].foliage, position, direction, length, width, tone, leaves.between(-0.34f, 0.34f));
                }
            }
            for (std::size_t lod = std::max(firstLod, std::size_t{1}); lod < levels.size(); ++lod) {
                spray(levels[lod].foliage, cluster, cell, cluster.angle, 0.38f);
                spray(levels[lod].foliage, cluster, (cell + 1) % leafColors, cluster.angle + pi * 0.5f, -0.48f);
                if (lod == 1) spray(levels[lod].foliage, cluster, (cell + 2) % leafColors, cluster.angle + 0.7f, 3.6f);
            }
        };

        constexpr int boughs = 12;
        for (int i = 0; i < boughs; ++i) {
            const float fraction = static_cast<float>(i) / (boughs - 1);
            const float h = 0.26f + 0.57f * fraction + growth.between(-0.018f, 0.018f);
            const float angle = phase + 2.39996f * i + growth.between(-0.33f, 0.33f);
            const glm::vec3 radial{std::cos(angle), 0, std::sin(angle)};
            const glm::vec3 sideways = glm::cross(up, radial);
            const float reach = spread * growth.between(0.84f, 1.12f) *
                (0.09f + 0.25f * std::sin(pi * (0.21f + 0.77f * fraction)));
            const glm::vec3 root = stem(h);
            const glm::vec3 elbow = root + radial * (reach * 0.48f) + up * (0.05f + reach * 0.08f);
            const glm::vec3 fork = root + radial * (reach * 0.79f) + up * glm::mix(0.105f, 0.060f, fraction);
            const glm::vec3 tip = root + radial * reach + up * glm::mix(0.157f, 0.068f, fraction);
            const float radius = trunkRadius * glm::mix(0.44f, 0.12f, fraction);
            for (std::size_t lod = firstLod; lod < levels.size(); ++lod) {
                if (lod == 2) {
                    if (i % 2 == 0 && fraction <= 0.85f) {
                        tube(levels[lod].bark, 3, {{root, radius}, {elbow, radius * 0.66f}, {tip, 0.0010f}});
                    }
                } else {
                    tube(levels[lod].bark, lod == 0 ? 8 : 5,
                        {{root, radius}, {elbow, radius * 0.66f}, {fork, radius * 0.34f}, {tip, 0.0010f}});
                }
            }
            const float crownSize = glm::mix(0.135f, 0.082f, fraction) * growth.between(0.87f, 1.16f);
            crown({tip + up * 0.030f, {crownSize * 1.14f, crownSize * 0.86f, crownSize}, angle}, i);
            for (int j = 0; j < 2; ++j) {
                const float sign = j == 0 ? -1.0f : 1.0f;
                const glm::vec3 twig = glm::mix(elbow, fork, 0.30f + 0.32f * j);
                const glm::vec3 end = twig + reach * (sideways * (sign * growth.between(0.24f, 0.54f)) +
                                                     radial * 0.17f) + up * glm::mix(0.11f, 0.044f, fraction);
                if (firstLod == 0) {
                    tube(levels[0].bark, 5, {{twig, radius * 0.51f},
                         {glm::mix(twig, end, 0.57f) - up * 0.013f, radius * 0.29f}, {end, 0.0007f}});
                }
                const float lobesize = crownSize * growth.between(0.78f, 1.01f);
                crown({end + up * 0.023f, {lobesize, lobesize * 0.84f, lobesize * 1.06f},
                       angle + sign * 0.85f}, i + j + 1);
            }
        }
        crown({stem(0.92f), {0.118f, 0.089f, 0.116f}, phase}, 2);
    }
    return trees;
}
