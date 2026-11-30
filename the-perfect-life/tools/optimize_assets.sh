#!/usr/bin/env bash
# Versions mobiles des modèles lourds (simplification meshoptimizer via gltf-transform).
# Usage : bash tools/optimize_assets.sh   (après fetch_assets.py)
set -e
cd "$(dirname "$0")/.."
mkdir -p assets/optimized
GT="gltf-transform"
command -v $GT >/dev/null || GT="npx -y @gltf-transform/cli@4"
opt() { # source ratio sortie [erreur]
  $GT simplify "$1" "/tmp/_s.glb" --ratio "$2" --error "${4:-0.01}" >/dev/null
  $GT resize "/tmp/_s.glb" "assets/optimized/$3.glb" --width 1024 --height 1024 >/dev/null
  echo "$3 ok"
}
opt assets/polyhaven/models/island_tree_01/island_tree_01.gltf 0.012 island_tree_01 0.04
opt assets/polyhaven/models/tree_small_02/tree_small_02.gltf 0.008 tree_small_02 0.04
opt assets/polyhaven/models/jacaranda_tree/jacaranda_tree.gltf 0.004 jacaranda_tree 0.05
opt assets/polyhaven/models/shrub_01/shrub_01.gltf 0.12 shrub_01
opt assets/polyhaven/models/potted_plant_01/potted_plant_01.gltf 0.2 potted_plant_01
opt assets/drive/realistic_tree.glb 0.2 realistic_tree
opt assets/drive/realistic_supercar.glb 0.35 realistic_supercar
opt assets/drive/realistic_sports_car.glb 0.3 realistic_sports_car
opt assets/drive/white_sports_car.glb 0.3 white_sports_car
# props répétés : budgets mobiles (quelques milliers de triangles chacun)
for spec in "shrub_02 0.15" "shrub_03 0.15" "shrub_04 0.15" "flower_gazania 0.15" "street_lamp_01 0.2" \
            "fire_hydrant 0.06" "potted_plant_02 0.12" "book_encyclopedia_set_01 0.12" "bananas 0.08" \
            "tea_set_01 0.15" "gaming_console 0.2" "dining_chair_02 0.35" "drawer_cabinet 0.35" \
            "modern_wooden_cabinet 0.35" "ceiling_fan 0.3" "security_camera_01 0.3" "ornate_mirror_01 0.3"; do
  set -- $spec
  opt "assets/polyhaven/models/$1/$1.gltf" "$2" "$1" 0.03
done
# voitures : version mobile plus légère
for c in realistic_supercar realistic_sports_car white_sports_car; do
  $GT simplify "assets/drive/$c.glb" "/tmp/_c.glb" --ratio 0.25 --error 0.01 >/dev/null
  $GT resize "/tmp/_c.glb" "assets/optimized/$c.glb" --width 1024 --height 1024 >/dev/null
  echo "$c ok"
done
