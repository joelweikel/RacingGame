#pragma once

#include "car.hpp"

inline constexpr std::size_t campTreeVariantCount = 4;
inline constexpr std::size_t campTreeLodCount = 3;

struct CampTreeMesh {
    MeshPart bark;
    MeshPart foliage;
};

using CampTreeMeshes = std::array<std::array<CampTreeMesh, campTreeLodCount>, campTreeVariantCount>;

// Each tree is rooted at the origin and measures approximately one unit from root to crown.
CampTreeMeshes buildCampTrees(std::size_t firstLod);
