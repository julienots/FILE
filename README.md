<p align="center"><img src="docs/brand/agr-logo.svg" alt="AGR ENGINE — Build Beyond Limits." width="420"></p>

# AGR ENGINE

[Communauté et 28 paquets](community/README.md) · [Créer un jeu avec un assistant](community/ASSISTANTS.md) · [Contribuer](CONTRIBUTING.md)

**Build Beyond Limits.** — un moteur de jeu propriétaire de **Superessence Studio**.

AGR ENGINE vise la place entre Godot et Unity : plus simple à prendre en main qu'Unity, assez puissant
pour des jeux commerciaux, et conçu **d'abord pour les smartphones Android**, avec un éditeur sur PC.

> **État actuel : phases 1 et 2 terminées ; éditeur (3), 2D (4), 3D (5), physique et scripts (6), animation, audio et interface (7), Android (8) : cœur terminé.**
> Socle technique, rendu Vulkan / OpenGL / OpenGL ES, ressources, éditeur visuel, systèmes 2D, 3D,
> physique 2D (Box2D) et 3D (Jolt), scripts Lua, **audio** (miniaudio), **interface de jeu** avec UI
> Builder et **animation** (courbes, timeline, machines à états) ; les deux modèles « Vitrine » sont
> jouables avec sons, musique, HUD et commandes tactiles. Les jeux s'**exportent** pour PC et pour
> **Android** (APK, App Bundle signés) ; ils n'ont pas encore été essayés sur un téléphone réel.
> L'éditeur de logique visuelle et la phase 9 (modèles, outils, plugins) sont les étapes suivantes.
> L'avancement détaillé et honnête est dans [docs/ROADMAP.md](docs/ROADMAP.md).

[Guide de production](docs/PRODUCTION.md) · Export Web 2D, cinématiques, éclairage, débogage à distance et mise en relation de deux joueurs.

**Pour commencer** : [tutoriel 2D](docs/TUTORIAL_2D.md) (un jeu de plateforme en 30 minutes) et
[tutoriel 3D](docs/TUTORIAL_3D.md) (orbes et ennemi qui poursuit) ; leurs scripts sont exécutés par les tests.
In English: [2D tutorial](docs/TUTORIAL_2D_EN.md), [3D tutorial](docs/TUTORIAL_3D_EN.md) (tested the same way).

![Éditeur AGR](docs/images/editor.png)

*L'éditeur AGR (Vulkan). Capture produite par le test automatisé de bout en bout.*

![Vitrine 3D](docs/images/editor_3d.png)

*Le modèle « Vitrine 3D » : matériaux PBR, modèles glTF importés, ombres, éditeur de matériau avec aperçu.*

![Vitrine 2D en jeu](docs/images/editor_play_2d.png)

*La « Vitrine 2D » en mode Jeu : HUD et boutons tactiles (le test automatisé clique sur « Saut »), machine à
états du héros (état courant en rouge), paramètres de l'Animator dans l'inspecteur.*

![Aperçu mobile](docs/images/editor_mobile.png)

*Aperçu « téléphone 20:9 portrait » : le HUD évite l'encoche simulée ; en mode Jeu, la souris agit comme un doigt sur les boutons tactiles.*

![Timeline d'animation](docs/images/editor_animation.png)

*La timeline d'animation : pistes, clés et règle temporelle d'un clip de propriétés.*

![Vitrine 2D](docs/images/editor_2d.png)

*Le modèle « Vitrine 2D » pendant la peinture de tuiles (même test automatisé). Toutes les images sont originales.*

## Ce qui fonctionne aujourd'hui

- Un **cœur C++20 modulaire** : logs, allocateurs mémoire avec statistiques, système de jobs
  multithread, bus d'événements, système de fichiers virtuel, UUID, handles générationnels.
- Un **ECS** à sparse sets (1 M d'entités mises à jour en ~3 ms sur un cœur).
- Des **scènes** avec hiérarchie ordonnée, transformations monde, duplication, sauvegarde et
  chargement JSON pilotés par la **réflexion** (la base de l'inspecteur de l'éditeur).
- Une **boucle moteur** à pas fixe bornée, adaptée aux appareils lents, avec statistiques d'image.
- Une **couche plateforme SDL3** : fenêtre, contexte OpenGL 3.3 (desktop) / ES 3.0 (Android),
  clavier, souris, multi-touch, cycle de vie mobile.
- Un **système de plugins** statiques et dynamiques avec dépendances ; le plugin d'exemple `Spin`
  ajoute un composant et son système sans toucher au moteur.
- Un **renderer** sur une couche GPU neutre (RHI) : backends **Vulkan 1.1** (choisi par défaut) et
  OpenGL 3.3 core / OpenGL ES 3.0 (repli automatique), caméras, lumière directionnelle, maillages intégrés éclairés, sprites triés et regroupés en lots,
  frustum culling, MSAA, échelle de rendu, **profils graphiques Ultra ➜ Ultra mobile** choisis
  automatiquement, temps GPU, captures d'écran ([détails](docs/RENDERING.md)).
- Un **gestionnaire de ressources** : chargement asynchrone, cache, budget d'upload par image,
  rechargement à chaud.
- Des **systèmes 2D** ([guide](docs/2D.md)) : feuilles de sprites et atlas, animation image par image,
  tilemaps (rendu limité à l'écran, enregistrement compressé) peintes directement dans l'éditeur,
  parallaxe, lumières 2D, particules 2D, modes d'échelle pour tous les formats d'écran.
- De la **3D** ([guide](docs/3D.md)) : import glTF / GLB, OBJ et FBX, matériaux PBR `.agrmat` (métal,
  rugosité, normal maps, émission, transparence), **animation squelettique** (skins et clips glTF,
  skinning GPU), soleil avec **ombres en cascades**, lumières ponctuelles et projecteurs, ciel procédural
  ou **ciel en image HDR avec éclairage par l'image** (harmoniques sphériques + reflets préfiltrés),
  **post-traitement HDR** (bloom, FXAA, étalonnage, vignettage), brume, tone mapping ACES,
  instanciation automatique.
- De la **physique** ([guide](docs/PHYSICS.md)) 2D (Box2D) et 3D (Jolt) : corps, formes, déclencheurs,
  tilemaps solides, rayons, synchronisés avec la scène.
- Des **scripts Lua 5.4** ([guide](docs/SCRIPTING.md)) : propriétés éditables, accès à tous les composants,
  entrées clavier / tactiles, physique, rechargement à chaud, erreurs localisées, bac à sable.
- De l'**audio** ([guide](docs/AUDIO.md)) : WAV / Ogg / MP3 / FLAC, bus de mixage (musique, effets,
  ambiance, interface, voix), audio spatial, sources dans la scène, vumètre.
- Une **interface de jeu** ([guide](docs/UI.md)) : canvas adaptatif à tous les écrans, ancres, images
  9-slice, textes TrueType, boutons, curseurs, mises en page, multi-touch ; **UI Builder** dans l'éditeur.
- De l'**animation** ([guide](docs/ANIMATION.md)) : clips de courbes sur n'importe quel champ, événements,
  machines à états avec fondus ; **timeline** et **éditeur de graphe** dans l'éditeur.
- L'**export** ([guide](docs/EXPORT.md)) : lecteur de jeu autonome, export PC, export **Android** (projet
  Gradle généré, APK de test, APK signé, App Bundle pour Google Play), sauvegarde locale, vibration,
  capteurs, zones sûres, aperçu mobile dans l'éditeur.
- Un **éditeur visuel** ([guide](docs/EDITOR.md)) : hub et assistant de projets, vue de scène 2D/3D avec
  gizmos, hiérarchie, inspecteur généré automatiquement, explorateur d'assets, console, statistiques,
  annuler/rétablir, mode jeu, rendu par le moteur sur les trois API.
- **159 tests unitaires (+ 1 test d'export Android réel, à activer), 39 tests GPU au pixel près, un test de bout en bout de l'éditeur** (3D, 2D, vitrine 3D, mode Jeu, HUD, UI Builder, aperçu mobile) **et le test d'un jeu exporté**, tous
  exécutés en Vulkan (avec *validation layers*), OpenGL et OpenGL ES ; contrôle de parité des images
  entre API, sanitizers (ASan/UBSan), benchmarks CPU et GPU, CI GCC/Clang/MSVC.

## Démarrage rapide

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
./build/release/bin/agr_editor           # l'éditeur (hub de projets)
./build/release/bin/agr_sandbox          # démo runtime · Échap : quitter · 1-5 : profils · F12 : capture
```

Prérequis et options : [docs/BUILDING.md](docs/BUILDING.md).

## Exemple

```cpp
#include "agr/platform/SdlPlatform.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/render/RenderPlugin.hpp"
#include "agr/runtime/Engine.hpp"

struct MyGame : agr::Application {
    agr::Status onStart(agr::Engine& engine) override {
        auto& scene = engine.scene();
        auto& reg = scene.registry();

        auto camera = scene.createEntity("Camera");
        reg.emplace<agr::CameraComponent>(camera);
        reg.get<agr::TransformComponent>(camera).position = {0.0f, 1.0f, 6.0f};

        auto sun = scene.createEntity("Sun");
        reg.emplace<agr::DirectionalLightComponent>(sun);
        reg.get<agr::TransformComponent>(sun).rotation = agr::math::Quat::fromEuler({-0.8f, 0.4f, 0.0f});

        auto player = scene.createEntity("Player");
        reg.emplace<agr::MeshRendererComponent>(player).color = {0.96f, 0.65f, 0.14f, 1.0f};
        reg.get<agr::TransformComponent>(player).rotation = agr::math::Quat::fromEuler({0.4f, 0.7f, 0.0f});
        auto badge = scene.createEntity("Badge", player);     // enfant de Player
        reg.get<agr::TransformComponent>(badge).position = {0.0f, 1.2f, 0.0f};
        reg.emplace<agr::SpriteRendererComponent>(badge).texture = "assets://textures/agr_mark.png";

        return engine.saveScene("user://level1.agrscene");
    }
    void onUpdate(agr::Engine& engine, const agr::FrameTime&) override {
        if (engine.input().keyPressed(agr::Key::Escape)) engine.requestQuit();
    }
};

int main() {
    agr::Engine engine({});
    engine.plugins().addStatic(std::make_unique<agr::RenderPlugin>());
    if (!engine.initialize(std::make_unique<agr::SdlPlatform>())) return 1;
    MyGame game;
    return engine.run(game);
}
```

## Organisation du dépôt

```
engine/
  core/       types, logs, mémoire, jobs, événements, fichiers, plugins (bas niveau)
  math/       vecteurs, quaternions, matrices, géométrie
  ecs/        entités, composants, vues
  scene/      scène, hiérarchie, réflexion, sérialisation
  runtime/    moteur, boucle, entrées, configuration, gestionnaire de plugins
  rhi/        interface GPU neutre + backends Vulkan et OpenGL / OpenGL ES
  assets/     images, gestionnaire de ressources, import de modèles (glTF, OBJ, FBX), matériaux
  render/     composants de rendu, renderer (PBR, ombres, sprites), profils, modèles, feuilles de sprites
  twod/       systèmes 2D : animation, particules, édition de tilemaps, atlas
  physics2d/  physique 2D (Box2D)       physics3d/  physique 3D (Jolt)
  script/     scripts Lua 5.4
  audio/      audio (miniaudio)          ui/  interface de jeu          animation/  clips et machines à états
  platform/   implémentation SDL3 (fenêtre, contexte GL, événements)
editor/       éditeur : core (logique testée), ui (panneaux ImGui), app, resources (polices, assets des modèles)
plugins/spin/ plugin dynamique d'exemple
apps/player/  lecteur de jeu (jeux exportés : exécutable PC, libmain.so Android)
apps/sandbox/ application de démonstration (scène 3D + 2D)
tools/        comparaison d'images, suppressions LSan, génération des ressources originales des modèles (2D, 3D, sons)
tests/        tests unitaires ; tests/gpu : tests de rendu au pixel près
benchmarks/   micro-benchmarks CPU ; benchmarks/gpu : benchmarks du renderer
docs/         architecture, ADR, feuille de route, identité visuelle
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Rendu et ressources](docs/RENDERING.md)
- [Éditeur](docs/EDITOR.md)
- [Systèmes 2D](docs/2D.md)
- [Rendu 3D](docs/3D.md)
- [Physique](docs/PHYSICS.md) · [Scripts Lua](docs/SCRIPTING.md)
- [Audio](docs/AUDIO.md) · [Interface de jeu](docs/UI.md) · [Animation](docs/ANIMATION.md)
- [Exporter un jeu (PC, Android)](docs/EXPORT.md)
- [Compilation](docs/BUILDING.md)
- [Feuille de route](docs/ROADMAP.md)
- [Écrire un plugin](docs/PLUGINS.md)
- [Benchmarks](docs/BENCHMARKS.md)
- [Règles de code](docs/CODING_STANDARDS.md)
- Décisions d'architecture : [langage et build](docs/adr/0001-language-and-build.md),
  [dépendances](docs/adr/0002-third-party-dependencies.md), [ECS](docs/adr/0003-ecs-design.md),
  [backends graphiques](docs/adr/0004-graphics-backends.md)
- [Identité visuelle](docs/brand/BRAND.md) · [Licences tierces](THIRD_PARTY_NOTICES.md)

---

© Superessence Studio. Tous droits réservés.
