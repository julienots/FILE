# Feuille de route

Légende : ✅ fait, compilé et testé · 🟡 partiel · ⬜ à faire.
Rien n'est coché sans code compilé, tests qui passent et un exemple qui l'utilise.

## Phase 1 — Architecture et socle technique ✅

| Élément | État | Où |
|---|---|---|
| Build CMake modulaire, presets, dépendances figées | ✅ | `CMakeLists.txt`, `cmake/` |
| Détection plateforme/compilateur, types, assertions, `Result<T>` | ✅ | `engine/core` |
| Logs multi-sorties (console, fichier, tampon circulaire, logcat) thread-safe | ✅ | `Log.hpp` |
| Allocateurs heap / linéaire / pool / par image + statistiques mémoire par catégorie | ✅ | `Memory.hpp` |
| Handles générationnels | ✅ | `Handle.hpp` |
| Système de jobs (parallelFor, compteurs, soumission groupée) | ✅ | `JobSystem.hpp` |
| Bus d'événements typé (synchrone + file thread-safe) | ✅ | `EventBus.hpp` |
| Système de fichiers virtuel sécurisé (`assets://`, `user://`), écritures atomiques | ✅ | `FileSystem.hpp` |
| Bibliothèque mathématique + géométrie (frustum, AABB, rayons) | ✅ | `engine/math` |
| ECS sparse-set avec vues, hooks, accès effacé | ✅ | `engine/ecs` |
| Scène : hiérarchie ordonnée, transformations monde, duplication, UUID | ✅ | `engine/scene` |
| Réflexion des composants (base de l'inspecteur) | ✅ | `Reflection.hpp` |
| Sérialisation JSON des scènes et des fragments (copier/coller, prefabs) | ✅ | `SceneSerializer.hpp` |
| Moteur : boucle à pas fixe bornée, statistiques d'image, limiteur d'images | ✅ | `Engine.hpp` |
| Entrées : clavier, souris, multi-touch avec phases | ✅ | `Input.hpp`, `SdlPlatform.cpp` |
| Cycle de vie mobile (arrière-plan, mémoire faible) | 🟡 | géré dans le code ; non testé sur un appareil Android |
| Plateforme SDL3 : fenêtre, contexte OpenGL 3.3 / GLES 3.0 | 🟡 | testé sous Linux (X11, Mesa) ; Windows compilé uniquement en CI ; Android en phase 8 |
| Système de plugins statiques et dynamiques avec dépendances | ✅ | `PluginManager.hpp`, `plugins/spin` |
| Tests unitaires, sanitizers, benchmarks, CI | ✅ | `tests/`, `benchmarks/`, `.github/workflows` |
| Identité visuelle (logo, palette, typographie) | ✅ | `docs/brand` |

## Phase 2 — Renderer et ressources ✅

| Élément | État | Où |
|---|---|---|
| RHI neutre (buffers, textures, pipelines, cibles, passes, blits, handles générationnels) | ✅ | `engine/rhi/include/agr/rhi/Rhi.hpp` |
| Backend OpenGL 3.3 core / OpenGL ES 3.0, chargeur intégré | ✅ | `engine/rhi/src/gl` — testé sur Mesa en GL et GLES |
| Dialecte de shaders unique GL / GLES, erreurs de compilation détaillées | ✅ | `RENDERING.md` |
| Backend Vulkan 1.1 (volk, VMA, glslang), sélection automatique et repli vers OpenGL | ✅ | `engine/rhi/src/vk` — tests GPU avec *validation layers*, parité d'image avec GL |
| Gestionnaire de ressources : cache, références, chargement asynchrone, budget d'upload, rechargement à chaud | ✅ | `engine/assets` |
| Images PNG / JPG / TGA / BMP / PSD / GIF / HDR | ✅ | stb_image |
| Images WEBP (avec / sans perte, alpha), SVG (rastérisé à sa taille ou à l'échelle voulue) | ✅ | libwebp 1.5.0, nanosvg ; `decodeImage`, `decodeSvg` ; test unitaire |
| Caméras perspective / orthographique, lumière directionnelle, ambiance | ✅ | `RenderComponents.hpp` |
| Maillages intégrés (cube, sphère, plan, quad) éclairés (Lambert + Blinn-Phong) | ✅ | PBR en phase 5 |
| Sprites : tri par calque/ordre/profondeur, lots par texture, sprite sheets (rectangle UV), miroir, pixel art | ✅ | `Renderer.cpp` |
| Frustum culling | ✅ | |
| Profils graphiques (échelle 3D, MSAA, taille de texture, limite FPS, budget d'upload) + sélection automatique | ✅ | `GraphicsProfile.hpp` |
| Statistiques : draw calls, triangles, culling, lots, temps CPU, temps GPU, mémoire GPU | ✅ | `RenderStats` |
| Captures d'écran PNG | ✅ | `RenderPlugin::requestScreenshot` |
| Tests GPU au pixel près (16 cas × OpenGL, OpenGL ES et Vulkan), benchmarks du renderer | ✅ | `tests/gpu`, `benchmarks/gpu` |
| Instancing, LOD, occlusion culling | ⬜ | phase 5 |
| Recréation des ressources après perte du contexte Android | ⬜ | phase 8 |

## Phase 3 — Éditeur visuel 🟡 (fondations complètes ; outils spécialisés dans les phases suivantes)

| Élément | État | Où |
|---|---|---|
| Hub de projets : projets récents, assistant (2D / 2.5D / 3D, modèle, nom, emplacement, cibles) | ✅ | `editor/ui/src/EditorApp.cpp` |
| Format de projet (dossier, `project.agrproject`, assets, scènes) | ✅ | `editor/core` |
| Interface Dear ImGui (docking) rendue par la RHI : Vulkan, OpenGL, OpenGL ES | ✅ | `ImGuiRenderer` |
| Thème AGR, polices Inter / JetBrains Mono, icônes vectorielles | ✅ | `Theme.cpp` |
| Vue de scène 3D et 2D, caméra d'édition (orbite, survol, panoramique, zoom, cadrage) | ✅ | `ViewportPanel` |
| Vue 2.5D dédiée | ⬜ | un projet 2.5D utilise la vue 3D |
| Gizmos déplacer / pivoter / échelle, local / monde, magnétisme, multi-sélection | ✅ | ImGuizmo |
| Grille adaptative, sélection par clic, icônes caméras / lumières, vue jeu | ✅ | |
| Hiérarchie : création, parentage, réordonnancement, renommage, masquage, verrouillage, suppression, glisser-déposer, recherche, groupes / dossiers | ✅ | `HierarchyPanel` |
| Inspecteur généré par la réflexion, ajout / retrait de composants (plugins compris) | ✅ | `InspectorPanel` |
| Explorateur d'assets : dossiers, vignettes, recherche, import, renommer, supprimer avec confirmation | ✅ | `AssetBrowserPanel` |
| Console, statistiques | ✅ | |
| Annuler / rétablir, indicateur de modifications, confirmation avant perte | ✅ | `UndoStack` (instantanés) |
| Jouer / pause / arrêter dans l'éditeur | ✅ | `EditorContext::play` |
| Tests : logique d'édition (11 cas) + test de bout en bout par entrées réelles sur 3 API, sous ASan | ✅ | `tests/test_editor.cpp`, `--smoke-test` |
| Prefabs en fichiers, éditeurs de matériaux / shaders / terrain / particules / animation / UI | ✅ | phases 4, 5, 7, 9 (éditeur de shaders en code ; pas de graphe de nœuds) |
| Panneaux détachables en fenêtres système | ⬜ | rendu multi-fenêtres à ajouter à la RHI |
| Onglets de scènes : plusieurs scènes ouvertes, chacune avec ses modifications non enregistrées, son historique, sa sélection et sa caméra ; Ctrl+Tab, Ctrl+W, clic du milieu, « + » ; quitter demande pour chaque scène modifiée | ✅ | `EditorContext::openSceneInNewTab` ; test unitaire + clic réel dans le test de bout en bout (3 API) |
| Sauvegarde automatique (intervalle réglable) et récupération après arrêt brutal (copies dans `.agr/autosave`, écriture atomique) | ✅ | `EditorContext::autosaveNow`, `pendingRecoveries` ; test unitaire |
| Dock « Signaux » : connecter dans l'inspecteur un signal d'une entité à une fonction du script d'une autre, sans code (enregistré dans la scène, appelé par `emit`) | ✅ | `ScriptComponent::connections`, `agr._emitWired` ; test unitaire + test de bout en bout |
| **Chemins** (Path / PathFollow, comme Godot) : courbe par les entités enfants, ouverte / fermée, lisse ; suiveurs en boucle, aller-retour ou arrêt, orientés 2D / 3D | ✅ | `twod/Paths` ; tests unitaires + test de bout en bout |
| **CSG** (comme Godot) : boîtes, sphères, cylindres combinés par union / soustraction / intersection (BSP), maillage recalculé à l'édition, opérandes en fil de fer | ✅ | `twod/Csg` ; tests (volumes exacts), test GPU, test de bout en bout |
| **GridMap** (comme Godot) : pièces (cubes, modèles, prefabs) peintes case par case et étage par étage dans la vue, avec collisions | ✅ | `twod/GridMap`, `editor/GridMapEditing` ; test unitaire + test de bout en bout |
| **Line2D / Polygon2D** (comme Godot) : lignes épaisses avec onglets, lissées ou fermées ; polygones concaves remplis | ✅ | `render/Shapes2D` ; tests unitaires + GPU |
| Collision des blocs CSG (collider Mesh suivant le maillage, corps réveillés quand il change) | ✅ | `Physics3DWorld` ; test de physique |
| Correction : vue de l'éditeur affichant les objets 3D presque transparents (alpha des surfaces opaques) | ✅ | `ImGuiRenderer::toImTextureOpaque` |
| **Renommer dans le projet** (au-delà de Godot 4) : une fonction ou un signal renommé dans tous les scripts (au jeton près : chaînes, commentaires et API `agr.*` intacts), les connexions de signaux et les messages des boutons de toutes les scènes et prefabs, avec aperçu | ✅ | `SymbolRefactor`, `script::renameSymbol` ; tests unitaires |
| **Budget mobile** (au-delà de Godot) : score de la scène face à un téléphone milieu de gamme (lumières, ombres, post-traitement, particules, scripts, mémoire des textures, appels de dessin, triangles), chaque dépassement avec sa correction et un bouton pour sélectionner le coupable | ✅ | `MobileBudget`, panneau « Budget mobile » ; test unitaire + test de bout en bout |
| Fenêtre « Paramètres du projet » (application, affichage, mobile, éditeur ; filtre ; validation avant écriture) | ✅ | `ProjectSettingsPanel` ; test de bout en bout |

## Phase 4 — Systèmes 2D 🟡 (cœur 2D terminé ; physique, squelettes, UI et ombres dans d'autres phases)

Guide : [2D.md](2D.md).

| Élément | État | Où |
|---|---|---|
| Feuilles de sprites `.agrsheet` (frames, pivots, clips), cache, rechargement à chaud, validation | ✅ | `render/SpriteSheet` |
| Découpe en grille et atlas (empaquetage, bordures répétées) depuis l'explorateur d'assets | ✅ | `twod/Atlas`, `AssetBrowserPanel` |
| Sprites sur frames de feuille, pivot par frame, sélection de frame et taille native dans l'inspecteur | ✅ | `Renderer`, `InspectorPanel` |
| Animation image par image (`SpriteAnimator`) | ✅ | `twod/SpriteAnimator` |
| Tilemaps : rendu limité aux cellules visibles, sérialisation RLE, redimensionnement | ✅ | `TilemapComponent`, `SceneSerializer` |
| Peinture de tilemaps dans la vue : pinceau, gomme, rectangle, remplissage, pipette, palette, annulation par geste | ✅ | `ViewportPanel`, `twod/TilemapEditing` |
| Parallaxe | ✅ | `ParallaxComponent` |
| Lumières 2D ponctuelles (16 visibles), sprites / tilemaps éclairés | ✅ | `Light2DComponent`, shader `sprite.lit` |
| Particules 2D (CPU), mélange additif, aperçu en mode édition | ✅ | `twod/Particles2D` |
| Modes d'échelle pour écrans mobiles (hauteur / largeur fixe, tout voir, rogner) | ✅ | `CameraComponent::scaleMode` |
| Menu Créer › 2D (Tilemap, Particules 2D, Lumière 2D, Couche de parallaxe), dépôt de feuilles dans la scène | ✅ | éditeur |
| Modèle « Vitrine 2D » avec art original reproductible | ✅ | `SceneTemplates`, `tools/generate_template_2d_art.py` |
| Tests : 9 unitaires 2D + 5 éditeur, 6 GPU au pixel près × 3 API, test de bout en bout (peinture à la souris, animation en jeu) | ✅ | `tests/test_twod.cpp`, `tests/gpu/test_renderer2d.cpp` |
| Collisions / physique 2D, formes de collision des tilemaps | ✅ | phase 6 (`TilemapCollider2D`) |
| Timeline d'animation | ✅ | phase 7 |
| Animation squelettique 2D | ✅ | `Skeleton2D`, `Bone2D`, `Skin2D` (déformation par os, poids automatiques), `TwoBoneIK2D` ; *Créer › Squelette 2D* ; chenille de la Vitrine 2D ; [ANIMATION.md](ANIMATION.md) |
| Canvas UI | ✅ | phase 7 |
| Ombres 2D | ✅ | `LightOccluder2D` (boîtes, cases de tilemap), cartes d'ombre polaires, bords doux, pénétration ; test GPU sur les 3 API |
| Normal maps 2D | ✅ | `SpriteRenderer.normalMap`, `Tilemap.normalMap`, `Light2D.height`, `tools/generate_normal_map.py` ; Vitrine 2D ; test GPU sur les 3 API |
| Particules : collisions (sol, sphères, boîtes), attracteurs, sous-émetteurs, étirement selon la vitesse, traînées (`Trail`) | ✅ | [2D.md](2D.md) ; tests CPU et GPU |
| Éditeur visuel de particules : courbes de taille, dégradés couleur / opacité, flipbook, 8 modèles avec textures originales, aperçu en direct | ✅ | `ParticleCurves` (`.agrparticle`), panneau *Effets de particules* ; [2D.md](2D.md) |
| Tuiles animées, autotiling, éditeur visuel de feuilles | ⬜ | phase 9 |

## Phase 5 — 3D 🟡 (rendu terminé : PBR, squelettes, ombres en cascades, post-traitement HDR, ciel en image + IBL ; terrain, eau, végétation, LOD et occlusion à venir)

Guide : [3D.md](3D.md).

| Élément | État | Où |
|---|---|---|
| Import glTF 2.0 / GLB (cgltf), OBJ + MTL, FBX (ufbx) : maillages, hiérarchie, matériaux, textures intégrées | ✅ | `assets/Model` |
| Normales et tangentes générées, avertissements d'import explicites | ✅ | `assets/Model` |
| Chargement asynchrone des modèles, upload GPU, rechargement à chaud, `instantiateModel` | ✅ | `render/ModelLibrary` |
| Matériaux PBR métal / rugosité `.agrmat` (couleur, métal-rugosité, normal, occlusion, émission, alpha mask / blend, double face, sans éclairage) | ✅ | `assets/Material`, shaders PBR |
| Lumière directionnelle avec ombres (carte stable, PCF selon le profil), points et projecteurs (8 max) | ✅ | `Renderer3D.cpp` |
| Ciel procédural, ambiance hémisphérique, brume, exposition, tone mapping ACES | ✅ | |
| Instanciation automatique (flux par instance sur les 3 API) | ✅ | RHI `instanceLayout`, renderer |
| Éditeur : glisser un modèle dans la scène, éditeur de matériau avec aperçu, lumières dans les menus | ✅ | `editor/ui` |
| Modèle « Vitrine 3D » avec ressources originales reproductibles | ✅ | `SceneTemplates`, `tools/generate_template_3d_art.py` |
| Tests : importeurs (5 cas), 6 cas GPU 3D × 3 API, éditeur, test de bout en bout | ✅ | `tests/test_models.cpp`, `tests/gpu/test_renderer3d.cpp` |
| Squelettes, skinning, animations des modèles | ✅ | glTF skins + clips, skinning GPU, testés sur les 3 API |
| Post-traitement HDR : bloom, FXAA, étalonnage, vignettage (selon le profil) | ✅ | `Renderer.cpp`, composant `PostProcess` |
| Ciel en image (.hdr / .png équirectangulaire) et IBL (harmoniques sphériques + mips préfiltrés) | ✅ | `assets/Environment`, `render/EnvironmentLibrary` |
| SSAO | ✅ | `PostProcess.ambientOcclusion` (mi-résolution, profils ultra à medium) ; test GPU sur les 3 API |
| Brouillard en hauteur (intégrale analytique, diffusion du soleil) et rayons de soleil | ✅ | `PostProcess.heightFog` / `lightShafts`, passe `Atmosphere` ; test GPU sur les 3 API |
| Décalques (16 par image, 4 images, fondu selon la pente et la hauteur, émission) | ✅ | composant `Decal`, appliqué dans le shader PBR ; test GPU sur les 3 API |
| Sondes de réflexion (capture étalée sur 6 images, préfiltrage GGX sur GPU, projection sur la boîte, 8 par scène) | ✅ | composant `ReflectionProbe`, `ReflectionProbes.cpp` ; test GPU sur les 3 API |
| Profondeur de champ (avant / arrière, sans halo) et exposition automatique (adaptation dans le temps) | ✅ | `PostProcess.depthOfField` / `autoExposure` ; tests GPU sur les 3 API |
| TAA, réflexions en espace écran, flou de mouvement | ⬜ | à planifier |
| Ombres en cascades (1 à 4 selon le profil, atlas, fondu entre cascades) | ✅ | `Renderer3D.cpp` |
| Ombres des projecteurs (SpotLight) | ✅ | 2 par image, atlas en perspective ; test GPU sur les 3 API |
| Ombres des lumières ponctuelles | ✅ | 1 par image, 6 faces dans l'atlas des lumières locales ; test GPU sur les 3 API |
| LOD automatique des modèles importés, portée de visibilité | ✅ | regroupement de sommets (3 niveaux), choix par taille à l'écran, `lodBias`, `visibilityRange` |
| Occlusion culling (composant `Occluder`, tampon de profondeur logiciel) | ✅ | `OcclusionBuffer` ; [3D.md](3D.md) ; test CPU + test GPU sur les 3 API ; rue de ville 131 → 4,5 ms |
| Fondu entre niveaux de détail (trame complémentaire, sans trou) et fondu avant la portée de visibilité (`visibilityFade`) | ✅ | `chooseLod`, shader PBR ; tests GPU sur les 3 API |
| Occulteurs générés depuis les maillages | ⬜ | à planifier |

## Phase 6 — Physique et scripting 🟡 (physique 2D / 3D avec couches, articulations et personnage, Lua, logique visuelle, formes maillage et débogueur terminés)

Guides : [PHYSICS.md](PHYSICS.md), [SCRIPTING.md](SCRIPTING.md).

| Élément | État | Où |
|---|---|---|
| Physique 2D Box2D v3 : corps statiques / cinématiques / dynamiques, boîtes, cercles, capsules, composés, déclencheurs, tilemaps solides, rayons, forces | ✅ | `agr::physics2d` |
| Physique 3D Jolt : corps, boîtes, sphères, capsules, composés, déclencheurs, masse imposée, rotation bloquée, rayons, forces | ✅ | `agr::physics3d` |
| Réseau : visibilité par joueur (propriétaire, portée, forçage), envoi des seuls changements, mot de passe, mesure de l'aller-retour et du trafic | ✅ | `Replication.cpp`, `NetSession.cpp` ; tests unitaires |
| Audio : égaliseur, phaser, décalage de hauteur, analyseur de spectre ; atténuations, Doppler, cônes de directivité ; clips alternatifs et variations aléatoires | ✅ | `AudioEffects.cpp`, `AudioSystem.cpp` ; tests unitaires |
| Éditeur : édition de plusieurs entités dans l'inspecteur, panneau Historique, palette de commandes, rechercher / remplacer et recherche dans tous les scripts | ✅ | `InspectorPanel.cpp`, `EditorCommands.cpp`, `ScriptEditorPanel.cpp` ; tests unitaires et de l'éditeur |
| Animation : IK en chaîne longue FABRIK (2D, 3D, limites, pôle), transitions interruptibles, masques pondérés | ✅ | `Fabrik.hpp`, `AnimationSystem.cpp` ; tests unitaires |
| Navigation : évitement entre agents (RVO), obstacles évités ou découpés, liens hors maillage (sauts, téléporteurs), modèles importés et colliders Mesh comme sources | ✅ | `NavigationSystem.cpp` ; tests unitaires |
| UI : listes et arbres repliables, boîtes de dialogue modales, sélecteur de couleur, champs multilignes, échelle et rotation des éléments | ✅ | `UISystem.cpp` ; tests unitaires, capture GPU |
| Éditeur de scripts intégré : coloration, vérification de syntaxe en direct, autocomplétion depuis l'API chargée, indentation, arbre de l'API | ✅ | `ScriptEditorPanel.cpp` ; test de l'éditeur |
| Scripts : signaux d'entité, bus d'événements, minuteurs, coroutines (`agr.wait`, `waitSignal`...), groupes sauvegardés, `agr.globals` (autoload) | ✅ | `ScriptRuntime.cpp` ; test unitaire |
| 2D : polygones (concaves découpés), chaînes lisses, plateformes traversables (one-way), `CharacterController2D` (move and slide, pentes, plateformes mobiles) ; requêtes de chevauchement et de lancer de formes 2D et 3D (C++ et Lua) | ✅ | `Physics2DWorld`, `Physics3DWorld` ; tests unitaires et Lua |
| Synchronisation scène ↔ physique (téléportations, plateformes cinématiques, reconstruction à l'édition), événements de contact | ✅ | |
| Scripts Lua 5.4 : cycle de vie, propriétés dans l'inspecteur, API entité / composants (réflexion) / entrées / temps / physique, bac à sable, chien de garde, erreurs localisées, rechargement à chaud | ✅ | `agr::script` |
| Éditeur : scripts et physique en mode Jeu, inspecteur de script, nouveau script, glisser un script sur un objet, affichage des collisions | ✅ | `editor/ui` |
| Modèles jouables : Vitrine 2D (plateforme, clavier et tactile), Vitrine 3D (lancer de balles) | ✅ | `SceneTemplates`, `assets/scripts` |
| Tests : 7 cas 2D, 4 cas 3D, 10 cas scripts, jeu des modèles sans écran, mode Jeu piloté au clavier dans le test de bout en bout | ✅ | `tests/` |
| **Éditeur de logique visuelle** (événements, conditions, variables, actions, boucles, minuteurs) | ✅ | `.agrlogic` compilé en Lua par le moteur, panneau « Logique visuelle » ; [LOGIC.md](LOGIC.md) |
| Couches de collision nommées (2D / 3D, rayons filtrés), articulations 2D / 3D (soudure, charnière, corde / ressort, glissière, rotule ; butées, moteurs, rupture), contrôleur de personnage 3D (marches, pentes, poussée) | ✅ | `Joint2D`, `Joint3D`, `CharacterController3D`, `physics_layers.json` ; [PHYSICS.md](PHYSICS.md) |
| Formes maillage / convexes 3D | ✅ | `Collider.shape` Mesh / Convex (modèles glTF, OBJ, FBX ; repli convexe des corps dynamiques) |
| Requêtes de chevauchement, contrôleur de personnage 2D | ⬜ | à planifier |
| Débogueur de scripts : points d'arrêt, pause, arrêt sur erreur, pas à pas (principal / détaillé / sortant), pile d'appels, variables, expressions | ✅ | `ScriptEngine::setBreakHandler`, panneau « Débogueur de scripts » ; [SCRIPTING.md](SCRIPTING.md) |
| Multijoueur de haut niveau : `NetSync` (transform interpolé, champs), propriétaires, apparitions réseau (joueurs arrivés en cours), RPC avec permissions, gros messages fragmentés, découverte en réseau local | ✅ | `net::Replicator`, [NETWORK.md](NETWORK.md) |
| Inférence de types : variables et paramètres typés, appels de fonctions annotées, opérateurs (comparaisons, `not`, `#`, `..`, arithmétique entière / décimale) | ✅ | `script/TypeCheck` ; test unitaire |
| Typage graduel des scripts : annotations `---@param` / `---@return` / `---@type` (syntaxe LuaLS) vérifiées dans l'éditeur (arguments, nombre d'arguments, retours, variables typées) | ✅ | `script/TypeCheck` ; branché sur `lint` ; test unitaire |
| Liaisons Luau | ⬜ | à planifier |

## Phase 7 — Animation, audio, UI 🟡 (audio, interface et animation de propriétés terminés ; squelettes, effets audio et widgets avancés à venir)

Guides : [AUDIO.md](AUDIO.md), [UI.md](UI.md), [ANIMATION.md](ANIMATION.md).

| Élément | État | Où |
|---|---|---|
| Audio miniaudio : WAV / Ogg / MP3 / FLAC, clips décodés ou en flux, voix (volume, hauteur, panoramique, boucle, fondus, limite) | ✅ | `agr::audio` |
| Bus (Master, Music, Effects, Ambient, Interface, Voice), coupure, pause du jeu, vumètre | ✅ | `AudioSystem` |
| Audio spatial (atténuation, panoramique) relatif à `AudioListener` ou à la caméra ; `AudioSource` piloté par la scène | ✅ | |
| Sortie absente (serveur, CI) : mixage silencieux en temps réel ; arrière-plan mobile : sortie suspendue | ✅ | testé sous Linux ; Android en phase 8 |
| Interface : canvas adaptatif (résolution de référence, largeur / hauteur), ancres, pivot, images 9-slice, textes TrueType UTF-8, boutons, curseurs, colonnes / lignes / grilles | ✅ | `agr::ui` |
| Pointeurs souris et multi-touch (plusieurs boutons maintenus), événements vers les scripts, `pointerOverUI` | ✅ | `UISystem`, `UIPlugin` |
| Widgets avancés : barres de progression, curseurs verticaux, listes déroulantes, onglets, infobulles, texte enrichi (couleurs, gras, souligné), thèmes `.agrtheme` | ✅ | [UI.md](UI.md) ; tests `tests/test_ui.cpp` |
| Rendu de l'interface en surimpression (pleine résolution, même avec échelle de rendu / MSAA) sur Vulkan, OpenGL, OpenGL ES | ✅ | `Renderer` (overlay) |
| Clips de propriétés : courbes (constante, linéaire, lissée, tangentes), tout champ réfléchi, enfants, événements | ✅ | `agr::animation` |
| Machines à états : paramètres, déclencheurs, conditions, tout état, instant de sortie, fondus, clips de sprite | ✅ | `AnimationSystem` |
| API Lua : `agr.audio`, `agr.ui`, textes, `setActive`, paramètres d'animation, rappels `onClick`, `onValueChanged`, `onAnimationEvent`, `onStateEnter` | ✅ | `agr::script` |
| Éditeur : UI Builder dans la vue Jeu, préréglages d'ancres, timeline, machine à états, mixeur, aperçu audio | ✅ | `editor/ui` |
| Modèles : sons générés, musique, HUD, boutons tactiles, héros à machine à états, objets animés | ✅ | `SceneTemplates`, `tools/generate_template_audio.py` |
| Tests : 7 audio, 6 interface, 6 animation, 3 scripts, 2 GPU (surimpression), modèles et bout en bout | ✅ | `tests/` |
| Animation squelettique (skinning glTF) | ✅ | voir ANIMATION.md |
| Mélange 1D (blend tree : Idle / Walk / Run par un paramètre, phases synchronisées) | ✅ | `AnimatorState.motions` ; éditeur de machine à états ; utilisé par le Duel des Tours |
| Espaces de mélange 2D (gradient band), couches avec masques et poids (scripts), IK 2D à deux os | ✅ | [ANIMATION.md](ANIMATION.md) |
| Couches additives, IK 3D (deux os avec pôle, visée) | ✅ | [ANIMATION.md](ANIMATION.md) |
| Morph targets, IK à chaînes longues | ⬜ | à planifier |
| Effets audio sur les bus : passe-bas, passe-haut, écho, réverbération, compresseur, distorsion, chorus ; mixage enregistré (`audio_buses.json`), éditeur, Lua | ✅ | [AUDIO.md](AUDIO.md) |
| Doppler, occlusion, bus personnalisés, égaliseur, pitch shift | ⬜ | à planifier |
| UI : masques et défilement, champs de saisie, cases à cocher, listes, texte enrichi, zones sûres (encoches), navigation manette | 🟡 | fait : zones défilantes découpées, champs de saisie (clavier virtuel), cases / radios, navigation clavier-manette, zones sûres ; reste : texte enrichi |
| Annuler / rétablir dans la timeline et la machine à états, sélection multiple de clés | ⬜ | à planifier |
| **Éditeur de logique visuelle** (reporté de la phase 6) | ✅ | voir phase 6 |

## Phase 8 — Android 🟡 (export APK / AAB et fonctions mobiles terminés ; aucun essai sur appareil réel)

Guide : [EXPORT.md](EXPORT.md).

| Élément | État | Où |
|---|---|---|
| Lecteur de jeu (`agr_player`) : exécute un jeu exporté avec tous les plugins ; exécutable PC, `libmain.so` Android | ✅ | `apps/player` |
| Format de jeu exporté (`game.json`, assets, scènes), lecture dans l'APK (`SdlFileProvider`) | ✅ | `GameManifest`, `agr::platform` |
| Export PC (dossier) depuis l'éditeur et en ligne de commande, vérifié par le test automatique du lecteur | ✅ | `GameExport`, test `agr_player_*` |
| Compilation croisée NDK (arm64-v8a, x86_64, API 26+, pages de 16 Ko) et modèles d'export | ✅ | presets `android-*`, `tools/build_android_templates.sh` |
| Projet Gradle généré (manifeste, activité, icônes, permissions, orientation), APK debug, APK signé, AAB | ✅ | `AndroidExport` ; vérifiés par `aapt2`, `apksigner`, `zipalign` |
| Signature : création de keystore, mots de passe jamais enregistrés | ✅ | |
| Fenêtre d'export de l'éditeur, export en arrière-plan avec journal ; job Android en CI | ✅ | `ExportPanel`, `.github/workflows/ci.yml` |
| Fonctions mobiles : sauvegarde locale, vibration, accéléromètre, gyroscope, zones sûres, orientation, écran allumé, bouton Retour | ✅ | `SaveStore`, `SdlPlatform`, API Lua |
| Arrière-plan : son suspendu, sauvegarde écrite, surface Vulkan libérée puis recréée | ✅ | testé sur bureau (libération / recréation de surface) ; pas sur appareil |
| Aperçu mobile dans l'éditeur (formats, zones sûres simulées, souris = doigt) | ✅ | vue Jeu |
| **Exécution sur appareil réel / émulateur, mesures** (démarrage, FPS, mémoire, batterie, thermique) | ⬜ | **non réalisé** : pas d'appareil ni de virtualisation dans l'environnement de développement |
| Icônes adaptatives, écran de démarrage, compression de textures ETC2 / ASTC, Play Asset Delivery | ⬜ | à planifier |
| Lancement direct sur un appareil connecté (adb) depuis l'éditeur | ⬜ | à planifier |

## Phase 9 — Templates, outils, plugins 🟡 (en cours)

Étapes : 1. fondations de gameplay (prefabs, actions d'entrée, localisation, navigation) ;
2. éditeurs avancés (terrain, eau, particules, shaders) ; 3. templates jouables ; 4. gestionnaire de
plugins / paquets et documentation intégrée.

| Élément | État | Où |
|---|---|---|
| **Prefabs** : instances liées (référence + différences), prefabs imbriqués, identifiants dérivés stables, appliquer / rétablir / dissocier, rechargement à chaud, `agr.instantiate` | ✅ | `scene/Prefab`, éditeur, [PREFABS.md](PREFABS.md) |
| Manettes (SDL3, 4 maximum) et **actions d'entrée** (clavier, souris, manette, zones et joystick tactiles), panneau Entrées, `agr.input.down/value` | ✅ | `runtime/InputActions`, [INPUT.md](INPUT.md) |
| **Localisation** : table CSV, langue du système, `UIText.localizationKey`, `agr.tr`, panneau Localisation, HUD des modèles en fr / en / es | ✅ | `runtime/Localization`, [LOCALIZATION.md](LOCALIZATION.md) |
| **Navigation** : A* sur grille 2D (tilemaps, colliders 2D), maillage 3D Recast / Detour (colliders 3D), reconstruction automatique, agents `NavAgent`, API Lua, affichage dans la vue | ✅ | `navigation`, [NAVIGATION.md](NAVIGATION.md) |
| **Terrain** : relief + 4 couches peintes (rendu PBR, ombres), collision Jolt, source de navigation, pinceaux (élever, abaisser, lisser, aplanir, peindre), textures originales | ✅ | `scene/Terrain`, [TERRAIN.md](TERRAIN.md) |
| **Eau** : vagues sur GPU, reflet du ciel (Fresnel), reflet du soleil, transparence | ✅ | composant `Water`, [TERRAIN.md](TERRAIN.md) |
| **Particules 3D** : formes d'émission (point, sphère, boîte, cône), gravité, traînée, espace local / monde, 7 préréglages, billboards face caméra (alpha ou additif), aperçu en mode édition | ✅ | `twod/Particles3D`, [3D.md](3D.md) |
| **Shaders personnalisés** (`.agrshader`) : fonctions `surface` / `vertex` branchées sur le PBR (ombres comprises), paramètres réglables par matériau (valeurs, couleurs, textures), rechargement à chaud, repli sur le shader standard en cas d'erreur ; **éditeur de shaders** avec aperçu en direct et erreurs à la ligne | ✅ | `assets/CustomShader`, `render/ShaderLibrary`, [SHADERS.md](SHADERS.md) |
| Templates : platformer 2D, RPG 2D/3D, tower defense, cartes, simulation, stratégie, survie, course, idle, tycoon, multijoueur extensible | ⬜ | étape 3 |
| **Génération procédurale** : bruits (Perlin, FBM, ridged, billow, Worley, warp), terrain à préréglages, érosion hydraulique et thermique, peinture automatique, donjons BSP (GridMap 3D / Tilemap 2D), WFC, dispersion de Poisson ; panneau de l'éditeur, API Lua | ✅ | module `procgen`, [PROCGEN.md](PROCGEN.md) |
| **Control rig 3D** : contact des pieds lu dans le mouvement, verrouillage anti-glisse, adaptation au sol (terrain, physique), alignement à la pente, bassin, inclinaison, os à ressort ; configuration automatique, panneau en direct | ✅ | `ControlRig3D`, [ANIMATION.md](ANIMATION.md) |
| **Serveur MCP (pilotage par IA)** : Claude, ChatGPT ou tout client MCP pilote l'éditeur (46 outils : scènes, entités, composants par réflexion, fichiers, scripts, jeu, touches, souris et variables des scripts en jeu, captures, génération, rig, mécaniques de jeu) ; HTTP local, relais stdio qui ouvre l'éditeur, jeton pour un tunnel ; une étape d'annulation par appel | ✅ | `editor/core/Mcp*`, panneau « Serveur MCP (IA) », [MCP.md](MCP.md) |
| **Mécaniques de jeu** : traversée 3D (saut de coyote, dash, course murale, rebords, nage, grappin), destruction en morceaux Voronoï, ragdoll actif (suit l'animation, vacille, tombe, se relève), combat (vie, équipes, combos, hitstop, hitboxes, mort en ragdoll), progression (variables, inventaire, équipement, quêtes, dialogues) en Lua et dans le panneau « Progression du jeu » | ✅ | `physics3d/Traversal3D`, `Destruction3D`, `Ragdoll3D`, `Combat3D`, `runtime/GameplayState`, [MECANIQUES.md](MECANIQUES.md) |
| Gestionnaire de plugins / paquets, documentation intégrée | ✅ | fenêtre « Plugins et paquets » (rechargement à chaud, paquets `.agrpkg`, dépôt local) ; panneau « Documentation » (F1) ; [PACKAGES.md](PACKAGES.md) |

## Phase 10 — Tests, optimisation, livraison ⬜
Format de scène binaire, empaquetage des assets, profilage sur appareils, installeur de l'éditeur,
jeu mobile de démonstration et APK.
