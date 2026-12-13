# Génération procédurale

Module `engine/procgen` (`agr::procgen`), exposé dans l'éditeur (*Affichage › Génération procédurale*,
ou la palette de commandes) et en Lua (`agr.procgen`). Tout est **déterministe** : la même graine
donne exactement le même résultat sur toutes les plateformes (PCG32, aucune dépendance à `rand()`).

## Briques

| Brique | En-tête | Contenu |
|---|---|---|
| Aléatoire | `Noise.hpp` | `Random` (PCG32 : `uniform`, `range`, `rangeInt`, `chance`), `hash32(seed, x, y, z)` |
| Bruits | `Noise.hpp` | `Noise(seed)` : Perlin 2D / 3D, FBM, *ridged multifractal*, *billow*, cellulaire (Worley : `f1`, `f2`, identifiant de cellule), déformation de domaine (`warp`) |
| Terrain | `TerrainGen.hpp` | 6 préréglages (Plaines, Collines, Montagnes, Île, Canyons, Dunes) + Personnalisé ; terrasses, vallées, falloff d'île, exposant ; érosion hydraulique (gouttes) et thermique (talus) ; peinture automatique par pente et altitude |
| Donjons | `Dungeon.hpp` | Découpage BSP, salles, couloirs de largeur réglable, boucles (pour éviter les culs-de-sac), portes, départ / sortie les plus éloignés, ennemis et trésors ; `dungeonConnected`, `dungeonDistances` |
| WFC | `Wfc.hpp` | *Wave Function Collapse* (modèle tuilé simple) : règles apprises d'un exemple (`learnWfcRules`), cases imposées, bords périodiques, nouvelles tentatives en cas de contradiction ; `wfcValid` vérifie chaque voisinage |
| Dispersion | `Poisson.hpp` | Échantillonnage de Poisson (Bridson) : distance minimale garantie, fonction de densité optionnelle |

### Terrain

`generateTerrain(TerrainComponent&, TerrainGenSettings)` remplit la grille de hauteurs du composant
`Terrain` existant (mêmes données que le pinceau de sculpture : le résultat se retouche à la main).
Ordre : bruit de base (FBM, ridged ou billow, avec déformation de domaine) → vallées → falloff d'île →
exposant → terrasses → érosion hydraulique → érosion thermique → peinture automatique.

- **Érosion hydraulique** : des gouttes descendent la pente, arrachent du sol quand elles accélèrent
  et le déposent quand elles ralentissent ; cela creuse des ravines et adoucit les pieds de pente.
  Réglages : nombre de gouttes, inertie, capacité, érosion, dépôt, évaporation, rayon.
- **Érosion thermique** : la matière glisse là où la pente dépasse l'angle de talus (35° par défaut).
- **Peinture automatique** : couche 0 herbe, 1 roche (pente > `rockSlopeDegrees`), 2 terre (pente
  intermédiaire), 3 sable (sous `sandHeight`). Les transitions sont fondues, pas en escalier.

Le rapport (`TerrainGenReport`) donne l'altitude min / max, la matière déplacée et le temps de calcul.

### Donjons

`generateDungeon(DungeonSettings)` renvoie une grille (`Empty`, `Floor`, `Corridor`, `Door`, `Wall`),
les salles, le départ, la sortie et les points d'apparition. Garanties testées : toutes les cases
praticables sont reliées, le départ et la sortie sont dans des salles différentes, les murs
entourent tout ce qui est praticable.

Dans l'éditeur, le donjon se construit :
- **en 3D** sur une `GridMap` (sol un étage sous les murs, murs sur les bords, marqueurs *Départ*,
  *Sortie*, *Ennemi n*, *Trésor n* à remplacer par des prefabs) ;
- **en 2D** sur une `Tilemap` (indices de tuiles choisis pour le sol, le mur et la porte).

## Panneau de l'éditeur

*Affichage › Génération procédurale*. Quatre onglets ; l'onglet suit la sélection (un `Terrain`
ouvre *Terrain*, une `GridMap` ou une `Tilemap` ouvre *Donjon*).

| Onglet | Cible | Action |
|---|---|---|
| Terrain | entité avec `Terrain` | préréglage, graine (*Hasard*), forme, érosion, peinture ; *Générer* |
| Donjon | `GridMap` (3D) ou `Tilemap` (2D) | taille, salles, couloirs, boucles, densité ; *Construire* |
| WFC | `Tilemap` | apprend les règles depuis la tilemap elle-même (ou une autre servant d'exemple), cases déjà posées conservées si demandé ; *Remplir* |
| Dispersion | entité avec `Terrain` | asset glissé depuis le panneau Assets (modèle ou prefab), distance minimale, pente max, plage d'altitude, échelle et rotation aléatoires ; évite les trous ; *Disperser* (groupe « Dispersion ») |

![Terrain Montagnes érodé et peint](images/editor_procgen_terrain.png)

![Donjon construit sur une GridMap](images/editor_procgen_dungeon.png)

Chaque génération est **une seule étape d'annulation** (Ctrl+Z revient à l'état d'avant).

## Lua

```lua
local h = agr.procgen.noise(x, y, seed)                  -- Perlin, -1..1
local v = agr.procgen.noise3(x, y, z, seed)
local f = agr.procgen.fbm(x, y, seed, 5, 2.0, 0.5)       -- octaves, lacunarité, gain
local r = agr.procgen.ridged(x, y, seed)                 -- 0..1, crêtes
local f1, f2, id = agr.procgen.cellular(x, y, seed)      -- Worley / Voronoï
for _, p in ipairs(agr.procgen.poisson(100, 100, 4, seed)) do spawn(p.x, p.y) end
local d = agr.procgen.dungeon{ width = 64, height = 48, seed = 7 }
local c = agr.procgen.caves{ width = 64, height = 48 }
local t = agr.procgen.wfc{ sample = {...}, width = 32, height = 32 }
```

La graine est optionnelle (1 par défaut). Signatures complètes : [API.md](API.md).

## Performances

Mesuré (build release, un cœur, conteneur Linux sans GPU dédié) avec
`agr_tests -ts="procgen bench" --no-skip -s` :

| Opération | Temps |
|---|---|
| Terrain 129×129, Montagnes, forme seule / avec érosion complète | 8 ms / 206 ms |
| Terrain 257×257, idem | 24 ms / 785 ms |
| Terrain 513×513, idem | 78 ms / 3,5 s |
| Donjon 96×64 | 0,11 ms |
| WFC 48×48, 3 tuiles | 7,8 ms |
| Poisson 100×100, d = 2 (1 921 points) | 5,9 ms |

L'érosion hydraulique domine : le nombre de gouttes croît avec la surface. Sur un terrain 513 ou
plus, baisser les gouttes du préréglage ou générer la forme d'abord puis éroder par passes.

## Tests

`tests/test_procgen.cpp` (suite *procgen*) : déterminisme, bornes des bruits, différences entre
préréglages, conservation de la matière par l'érosion, connexité des donjons, validité de chaque
voisinage WFC, distance minimale de Poisson. `tests/test_procgen_editor.cpp` : construction sur
GridMap / Tilemap, remplissage WFC, dispersion sur un terrain. `tests/test_script.cpp` : API Lua.
Le smoke test de l'éditeur capture `editor_procgen_terrain.png`, `editor_procgen_scatter.png` et
`editor_procgen_dungeon.png`.

## Limites

- Pas de génération par morceaux en cours de jeu (monde infini) : la génération s'applique à un
  terrain de taille fixe. Les briques (bruits, Poisson) suffisent pour l'écrire en Lua ou en C++.
- WFC : modèle tuilé simple (voisinage 4 directions, 64 tuiles au plus), pas de modèle « overlapping ».
- Pas de graphe de nœuds pour composer les bruits (les réglages sont des champs).
