# LOST KINGDOM 3.12.0 — Cahier des charges « La Faille du Roi Perdu »

Demande de Julien (14/12/2026) : une zone comme dans le reel envoyé (une forteresse dans un canyon),
le jeu plus réaliste et plus humain, sans bug, une herbe plus serrée, une eau « ultra poussée », et l'APK.
Base : branche `claude/lost-kingdom-mocap-sloyd` (3.11.0, la plus récente). Le reel n'a pas pu être
ouvert (Instagram bloqué par le réseau de la session) : la zone suit la description de Julien.

## 1. La Faille du Roi Perdu (nouvelle zone, Canyons Écarlates)
Référence visuelle : une forteresse de pierre posée sur un éperon rocheux au milieu d'une gorge
profonde, reliée aux deux rives par des ponts, une rivière tout au fond.

Terrain
- Gorge étroite et sinueuse (35 à 60 m de large), profonde d'environ 70 m, taillée dans un haut plateau.
- Parois quasi verticales, en strates horizontales (grès rouge, bandes claires/sombres), corniches.
- Un éperon (île rocheuse) au cœur d'un méandre, presque aussi haut que le plateau : la forteresse est dessus.
- Rivière au fond, avec courant, rapides, écume ; une cascade en tête de gorge qui tombe du plateau.
- Le terrain doit rester jouable : on ne tombe pas sans fin, un sentier descend jusqu'à la rivière.

Forteresse
- Donjon, tours rondes et carrées, courtine qui suit le bord de l'éperon, créneaux, toits.
- Deux ponts de pierre en arches qui enjambent la gorge vers chaque rive.
- Pierre de taille de la couleur du grès local (elle sort de la roche), patine, joints.
- Pierre de voyage, lieu sur la carte, nom affiché à la découverte.

Ambiance
- Brume au fond de la gorge, lumière rasante, ombres longues des parois.
- Son : rivière qui gronde en écho, vent dans la gorge.
- Rapaces qui tournent au-dessus.

## 2. Réalisme général
- Étalonnage : sortir du voile jaune délavé, contraste et couleurs naturels, tonemapping filmique.
- Roche : texture triplanaire sur les pentes raides (fini l'étirement des textures sur les falaises).
- Pas de régression sur les régions existantes, ni sur les performances mobiles (profils bas conservés).

## 3. Herbe plus serrée
- Plus de brins par m², plus fins, variations de couleur et de hauteur, base plus sombre (occlusion),
  translucidité au contre-jour. Garder la distance LOD et les profils bas.

## 4. Eau « ultra poussée »
- Vagues Gerstner multi-octaves (maillage plus fin près de la caméra), normales détaillées.
- Réfraction réelle du fond (scène opaque) + absorption selon la vraie profondeur.
- Fresnel physique, reflets SSR conservés, scintillement solaire, écume aux rives et aux rapides,
  diffusion dans les crêtes (lumière qui traverse les vagues), courant des rivières, caustiques.
- Profils bas (WATER_SIMPLE) toujours fonctionnels.

## 5. Qualité / livraison
- `lk_tests` sans échec, scénarios autoplay existants verts, nouveau scénario `faille`.
- Captures avant/après. Pas de test annoncé sans l'avoir exécuté.
- APK 3.12.0 signé, versionCode 65, copié dans `release/`.
- README : nouveautés, vérifications réellement exécutées, limites connues.
