#include "agr/twod/GridMap.hpp"

#include <sstream>

#include "agr/scene/Reflection.hpp"

namespace agr {

std::vector<std::string> gridMapPalette(const GridMapComponent& g) {
    std::vector<std::string> out;
    std::stringstream ss(g.palette);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const auto b = item.find_first_not_of(" \t"), e = item.find_last_not_of(" \t");
        if (b != std::string::npos) out.push_back(item.substr(b, e - b + 1));
    }
    return out;
}

void registerGridMapComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<GridMapComponent>()) return;
    reg.add<GridMapComponent>("GridMap")
        .category("3D")
        .description("3D grid of pieces (models, prefabs, cubes) painted cell by cell, floor by floor: walls, floors, dungeons, cities.")
        .field("cellSize", &GridMapComponent::cellSize, {.tooltip = "Size of a cell", .speed = 0.05f})
        .field("palette", &GridMapComponent::palette,
               {.tooltip = "Pieces, comma-separated: cube, sphere, plane, assets://model.glb, assets://piece.agrprefab"})
        .field("item", &GridMapComponent::item, {.tooltip = "Palette entry painted (editor)", .rangeMin = 0.0f, .rangeMax = 255.0f})
        .field("floor", &GridMapComponent::floor, {.tooltip = "Level painted (editor; Page Up / Page Down)", .rangeMin = -64.0f, .rangeMax = 64.0f});
}

} // namespace agr
