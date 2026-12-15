# Cahier des charges : AGR à 80 % de Godot

Demande du développeur (14 décembre 2026) : « Atteins 80 % ». Référence : Godot 4 sans addons,
grille de [COMPARAISON_GODOT.md](COMPARAISON_GODOT.md).

## Méthode de score (rendue reproductible)

Chaque élément a un poids (son importance pour sortir un jeu) et un pourcentage. Le score borné
est la moyenne pondérée des pourcentages plafonnés à 100 %. Le calcul est fait par
`tools/score_godot.py`, qui lit le tableau de COMPARAISON_GODOT.md : plus de chiffre global
estimé à la main.

Point de départ après audit du code (l'ancien tableau sous-estimait l'audio, le réseau, la
navigation, l'interface, le scripting et l'animation, et surestimait le total) : **75,7 %**.

## Règles

- Uniquement des fonctions réelles, branchées dans le moteur, exposées (composant, Lua ou
  panneau) et couvertes par des tests. Aucun pourcentage relevé sans code.
- Chaque ligne du tableau garde la liste honnête de ce qui manque encore face à Godot.
- Rien de payant.

## Lots

### Lot 1 : rendu 3D (65 → 78 %)
- **Illumination globale par sondes** (`GIVolume3D`) : grille d'au plus 336 sondes d'irradiance
  cuite sur le processeur par lancer de rayons (BVH SAH), éclairage direct et ombres à chaque
  impact, ciel, plusieurs rebonds, sondes enfouies écartées, harmoniques sphériques L1 ;
  interpolation trilinéaire pondérée par l'orientation dans le shader PBR ; recuisson
  automatique en arrière-plan quand la scène change (éditeur) ou au chargement (jeu).
- **Upscaling net** à la place du bilinéaire quand l'échelle de rendu est inférieure à 1 :
  bicubique Catmull-Rom (9 lectures) puis affûtage adaptatif au contraste (principe de CAS).
  Décision : pas de FSR 1 réécrit de mémoire, qui porterait un nom qu'il ne mérite pas ;
  l'algorithme est nommé tel qu'il est dans la doc et dans la comparaison.

### Lot 2 : éditeur (68 → 76 %)
- Sélection par rectangle dans la vue de scène.
- Éditeur de thèmes d'interface (`.agrtheme`) avec aperçu.
- Panneau de l'illumination globale (cuisson, progression, aperçu des sondes).

### Lot 3 : scripting et animation (72 → 82 %, 80 → 86 %)
- Profileur automatique des fonctions Lua (temps propre et total, appels, par fichier et ligne).
- Propriétés exportées de type vecteur, couleur, énumération et entité.
- Reciblage d'animation (retargeting) entre squelettes humanoïdes de noms différents
  (Mixamo, Rigify, Unreal, français), avec correction de pose de repos.

### Lot 4 : interface et 2D (70 → 82 %, 75 → 86 %)
- Conteneurs Split, Margin, Center ; champ numérique SpinBox ; texte enrichi `[img]`, `[size]`,
  `[font]`.
- Composant Camera2D : suivi, lissage, limites, zone morte, tremblement.
- Tri par Y des sprites ; tilemaps isométriques et hexagonales.

### Lot 5 : audio, bruits, localisation, assets (85 → 93 %, 85 → 100 %, 80 → 92 %, 70 → 80 %)
- Effets limiteur, passe-bande, coupe-bande, panoramique, élargisseur stéréo ; playlists et
  musique interactive (enchaînements synchronisés).
- Bruits Simplex (OpenSimplex2) 2D / 3D, bruit de valeur, cellulaire 3D, textures de bruit.
- Import / export gettext `.po` et extraction automatique des chaînes (scènes, scripts).
- Réglages d'import par asset (fichier `.import` à côté de l'asset) ; import `.blend` par le
  Blender installé, s'il y en a un.

### Lot 6 : documentation (55 → 62 %)
- Une page ou section par fonction ajoutée ; RENDERING.md remis à jour (sa section « Limites »
  date d'avant le post-traitement).

## Vérification

Suite complète `agr_tests`, test automatique de l'éditeur, captures regardées pour le rendu, puis
recalcul du score par le script.
