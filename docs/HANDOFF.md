# AGR ENGINE — État du projet et reste à faire (passation)

Document destiné à la personne ou à l'IA qui reprend le développement. Le dépôt contient tout le
travail (branche `ccr-36023c54-c5ozsq`). Langue du projet : interface, docs et textes du jeu en
français ; code, commentaires et messages du moteur en anglais.

## 1. Le cahier des charges (résumé)

Moteur propriétaire C++20 « AGR ENGINE » (éditeur Superessence Studio, « Build Beyond Limits. »),
entre Godot et Unity : modulaire, Vulkan + OpenGL / GLES, CMake, SDL3, ECS, physique, scripts,
éditeur professionnel, 2D / 3D, priorité mobile Android, modèles de jeux, outils, docs, tests.
Développement en 10 phases. Règles strictes : **pas de faux boutons, pas de fonction simulée
présentée comme terminée, ne jamais supprimer de ressources sans autorisation, gestion d'erreurs,
tests automatisés, docs, benchmarks ; ne jamais dire qu'un module est fini s'il ne marche pas.**

## 2. Ce qui est fait (vérifié par des tests)

| Phase | État | Docs |
|---|---|---|
| 1 Architecture (core, math, ECS, scène, sérialisation, VFS, jobs, plugins) | ✅ | ARCHITECTURE.md |
| 2 Rendu (RHI OpenGL / GLES / Vulkan, renderer forward) | ✅ | RENDERING.md |
| 3 Éditeur (ImGui, hiérarchie, inspecteur, vue, gizmos, undo, assets, console, stats) | ✅ | EDITOR.md |
| 4 2D (sprites, feuilles, tilemaps, lumières 2D, parallaxe, particules) | ✅ | 2D.md |
| 5 3D (PBR, glTF/OBJ/FBX, ombres en cascades, IBL, post-traitement, squelettes, instanciation) | ✅ | 3D.md |
| 6 Physique 2D (Box2D) / 3D (Jolt), scripts Lua | ✅ (sauf éditeur de logique visuelle) | PHYSICS.md, SCRIPTING.md |
| 7 Animation, audio, UI | ✅ | ANIMATION.md, AUDIO.md, UI.md |
| 8 Android (player, export APK / AAB signés, mobile : zones sûres, capteurs, vibreur…) | ✅ | EXPORT.md |
| 9.1–9.4 Prefabs, entrées / manettes, localisation, navigation (A* 2D, Recast/Detour), terrain, eau, particules 3D, shaders personnalisés + éditeur | ✅ | PREFABS.md, INPUT.md, LOCALIZATION.md, NAVIGATION.md, TERRAIN.md, SHADERS.md |
| 9.5 Modèles de jeux : plateforme 2D, RPG 2D, RPG 3D, tower defense, cartes, simulation (ferme), stratégie, survie, course, idle, tycoon, multijoueur (arène, réseau UDP `agr.net`), **aventure 2.5D « Les Ruines d'Ambre »**, **combat de cartes « Duel des Tours »** | ✅ jouables et testés | NETWORK.md, ce document |
| 9.7 Génération procédurale (terrain, érosion, donjons, WFC, dispersion) et control rig 3D (pieds au sol, verrouillage, bassin, inclinaison, os à ressort) | ✅ testés (unitaires + smoke test éditeur) | PROCGEN.md, ANIMATION.md, COMPARAISON_GODOT.md, CAHIER_PROCGEN_CONTROL_RIG.md |
| 9.8 Serveur MCP : une IA (Claude, ChatGPT...) pilote l'éditeur, 46 outils (dont souris en jeu, variables des scripts, mécaniques), HTTP + relais stdio, tunnel avec jeton, une annulation par appel | ✅ testé (12 cas unitaires, smoke test, SDK MCP officiel contre l'éditeur lancé) | MCP.md, CAHIER_MCP.md |
| 9.9 Mécaniques de jeu : traversée 3D (dash, course murale, rebords, nage, grappin), destruction Voronoï, ragdoll actif avec relevé, combat (vie, combos, hitstop, hitboxes), progression (variables, inventaire, quêtes, dialogues) en Lua et panneau « Progression du jeu » | ✅ testé (unitaires, smoke test avec captures) | MECANIQUES.md, CAHIER_MECANIQUES.md |

Livrables : `dist/AGR-ENGINE-Android.apk` (menu + 13 jeux, arm64, signé avec une clé de
démonstration), `dist/Les-Ruines-d-Ambre.apk` (le jeu 2.5D complet seul) et `dist/Robo-et-les-Cristaux.apk` (ces fichiers ne sont pas versionnés : `dist/`
est ignoré ; les recréer avec la section 5). **Les APK n'ont jamais été lancés sur un vrai
téléphone** (pas d'appareil ici) : à valider en priorité.

## 3. Ce qui reste à faire (par priorité)

1. **Validation sur appareil Android** réel (performances des modèles 3D, tactile, audio, réseau
   local de l'arène, retour arrière). Corriger ce qui casse.
2. **`docs/TEMPLATES.md`** : guide des 13 modèles (règles, scripts dans `assets/games/scripts/`,
   comment les modifier) ; mettre à jour `docs/ROADMAP.md` (lignes « Templates » de la phase 9 encore
   ⬜) et EDITOR.md (option `--template-gallery`).
3. ~~Phase 9.6 — plugins / paquets / documentation intégrée~~ : **fait** (docs/PACKAGES.md ; panneau
   Documentation, F1). Reste : dépôt en ligne et signature des paquets, résolution des dépendances.
4. ~~Éditeur de logique visuelle~~ : **fait** (docs/LOGIC.md). Reste : sous-graphes, commentaires,
   débogage pas à pas.
5. **Écart restant avec Godot / Unity (honnêtement)** : pas d'éditeur d'animation de tweens
   visuel, pas d'éditeur de logique visuelle, pas de magasin d'assets, pas d'export iOS / Web /
   consoles, art des modèles de jeux procédural (simple), aucune validation sur appareils réels.
   **Outils avancés encore absents** : éditeur d'animation de particules par courbes, ~~profiler détaillé par système~~ (fait : panneau Profileur), gestionnaire de build multi-cibles
   (l'export PC / Android existe), éditeur de shaders par nœuds (les shaders GLSL existent).
6. **Phase 10 — tests, optimisation, livraison** : format de scène binaire, empaquetage /
   compression des assets, profilage sur appareils, installeur de l'éditeur (Windows / Linux /
   macOS), CI (GitHub Actions) exécutant les suites, jeu mobile de démonstration finalisé (le menu
   des 13 modèles et « Les Ruines d'Ambre » en tiennent lieu pour l'instant).
7. **Éditeur sur Android** (demande prioritaire : « le moteur sur mobile ») — **compilé et empaqueté,
   jamais lancé sur un appareil** : `tools/build_android_editor.sh` produit
   `dist/AGR-ENGINE-Editor-Android.apk` (éditeur = `libmain.so`, preset `android-editor-arm64`).
   Au premier lancement, `editor/app/main.cpp` extrait les ressources (`assets/game/assets/
   editor_resources`, index `files.txt`) dans le stockage interne ; les projets sont dans
   `<stockage de l'app>/Projects` ; orientation paysage ; échelle d'interface = densité x 0,8 ;
   import par sélecteur natif, « Ouvrir dans l'explorateur », « Parcourir » et l'export sont grisés
   avec une explication (`kDesktopFileAccess`). À faire : **tester sur téléphone / tablette** ;
   mode mobile fait (disposition, gestes, économie : voir EDITOR.md, testé par `--mobile-test`) —
   reste : glisser-déposer au doigt (aujourd'hui seul un geste d'abord horizontal le permet),
   clavier virtuel à vérifier sur appareil ; import de fichiers
   (sélecteur Android, URI content://) ; partage / export d'un projet (zip) vers un PC ; lancer le
   jeu en plein écran depuis l'éditeur.

### Les deux jeux complets

**« Les Ruines d'Ambre »** (`SceneTemplate::GameAdventure25D`, `games/Adventure25D.cpp`, scripts
`ambre_*.lua`) : aventure-action 2.5D (décor 3D, personnages en sprites inclinés). Six salles décrites
par des données (`levels()`) : tutoriel avec panneaux, pièges à pics, gouffre à pierres de gué,
énigme des dalles (« lights out » 2 x 2 qui fait apparaître la 3e gemme), épreuve, boss (écrasement
annoncé, sbires, furie à mi-vie avec pluie de rochers). Ennemis : slimes, chauves-souris, archers
squelettes (flèches parables), brutes de pierre (charge, étourdies contre les murs). Jarres, coffres,
pièces, cœurs. Boutique entre les salles (cœurs max, épée, roulade, potion de garde), pièces
conservées, 3 étoiles par salle (finie, toutes les pièces au sol, temps de référence), choix des
salles, options (musique, effets, langue fr / en / es), histoire, pause, sauvegarde `ambre`.
Test : « 2.5D adventure » (partie complète sans écran) ; APK : test opt-in « 2.5D game APK ».

**« Robo et les Cristaux »** (`SceneTemplate::GamePlatformer`, `games/Platformer.cpp` avec la classe
`LevelBuilder`, scripts `plat_*.lua` + `platformer_player.lua`) : plateforme 2D, cinq niveaux à
thèmes empilés dans la scène (prairie, collines, grotte, lac, château), 3 cristaux cachés par niveau,
ressorts, plateformes mobiles qui portent le héros, blocs friables, slimes, hérissons (on ne saute pas
dessus), chauves-souris, poissons sauteurs, canons ; saut tolérant (coyote time, tampon) et saut
variable ; cœurs, point de passage, résultats, choix des niveaux, options, histoire, sauvegarde
`plat`. Test : « platformer » ; APK : test opt-in « demo game APK ».

**« Duel des Tours »** (`SceneTemplate::GameArenaBattle`, `games/ArenaBattle.cpp`, scripts
`duel_game/unit/tower.lua`) : combat de cartes en temps réel façon jeu mobile d'arène. Élixir (+1 toutes
les 2,8 s, double dans la dernière minute), main de 4 cartes tirées d'un paquet de 6 (chevalier,
archères, géant, gobelins, boule de feu, mini-tank) glissées sur sa moitié de l'arène ou touchées puis
posées, unités qui passent par les ponts (maillage de navigation) et visent unités puis tours, tours qui
tirent, roi qui s'éveille, couloir ouvert quand une tour de princesse tombe, IA adverse, 3 minutes puis
mort subite, couronnes, trophées sauvegardés (`duel.trophies`). Test : « arena battle ».

Moteur pour ce genre de jeux : gestes tactiles (`agr.input.gestures/drag/pinch/tapped`, INPUT.md) et
caméra de stratégie `assets://scripts/strategy_camera.lua` (test « strategy camera script »). Ce qui
manque pour un vrai jeu mobile en ligne : serveurs de jeu et matchmaking (seul `agr.net` en réseau local
existe), comptes, achats intégrés, notifications, classements en ligne.

Art et sons originaux : `tools/generate_ambre_assets.py`, `tools/generate_platformer_assets.py`.
À faire : équilibrage sur appareil (difficulté, tactile), plus de niveaux, personnages dessinés à la
main.

Limites connues documentées dans chaque fichier `docs/*.md` (sections « Limites actuelles »).
Points d'attention : `agr.loadScene` dans l'éditeur en mode Jeu remplace la scène jouée (prévu pour
le player) ; le template x86_64 Android n'est pas reconstruit dans `build/export_templates`.

## 4. Organisation du code

- `engine/<module>/` : core, math, ecs, scene, rhi (gl, vk), assets, runtime, render, twod, audio,
  ui, animation, physics2d, physics3d, navigation, net, script, platform. Chaque module :
  `include/agr/<module>/`, `src/`, `CMakeLists.txt` (`agr_add_module`).
- `editor/core` (logique testable : projet, modèles de scènes `SceneTemplates.cpp` et
  `games/*.cpp`, export), `editor/ui` (panneaux ImGui), `editor/app`.
- `editor/resources/templates/assets/` : assets copiés dans chaque nouveau projet (art original
  généré par `tools/generate_*.py`, scripts Lua des jeux dans `games/scripts/`, textes
  `localization.csv` fr / en / es).
- `apps/player` : le lecteur de jeux (PC et Android). `tests/` : doctest (unitaires, éditeur,
  modèles de jeux joués sans écran), `tests/gpu/` (rendu sur les 3 API).

## 5. Compiler et tester

```bash
cmake --preset debug && cmake --build --preset debug          # aussi : release, clang (-Werror), asan
Xvfb :99 -screen 0 1280x800x24 & export DISPLAY=:99
./build/debug/bin/agr_tests                                    # unitaires + modèles de jeux
AGR_TEST_API=gl ./build/debug/bin/agr_gpu_tests                 # gl, gles, vulkan
./build/debug/bin/agr_editor --vulkan --smoke-test /tmp/smoke   # test de bout en bout de l'éditeur
./build/debug/bin/agr_editor --opengl --template-gallery /tmp/g # capture des 13 jeux (AGR_GALLERY_ONLY=n, AGR_GALLERY_LUA=code)
# Android : NDK + SDK requis
ANDROID_NDK_HOME=… tools/build_android_templates.sh build/export_templates arm64-v8a
ANDROID_HOME=… AGR_EXPORT_TEMPLATES=$PWD/build/export_templates AGR_ENGINE_APK=$PWD/dist/AGR-ENGINE-Android.apk \
  ./build/debug/bin/agr_tests -tc="engine showcase APK*"
```

## 6. Pièges rencontrés (à connaître)

- MCP : les outils s'exécutent dans `EditorApp::onUpdate` (appel `McpPanel::poll`), avant le
  dessin ; un outil asynchrone (capture, touches tenues) répond plus tard par `hooks.screenshot` ou
  `hooks.everyFrame`. Ne jamais garder une référence à l'`EditorContext` entre deux images :
  fermer le projet le recrée, relire `hooks.context()`.
- MCP stdio : stdout transporte le protocole, rien d'autre ne doit y écrire (le relais n'ajoute
  pas de journal ; l'éditeur qu'il lance a stdout et stderr fermés).
- Les SDK MCP lancent le relais avec un environnement réduit (pas de `DISPLAY` ni
  `XAUTHORITY`) : sous Linux l'éditeur ouvert par le relais peut ne pas trouver l'écran.

- ECS : créer des entités / composants peut invalider les références `auto&` obtenues avant ;
  relire le composant après chaque création.
- Désactiver une entité détruit l'instance de son script ; la réactiver la recrée (`onStart`).
- Les composants d'un module doivent être enregistrés avant de sauvegarder une scène qui les
  utilise (sinon ils sont perdus).
- Traducteur Vulkan des shaders : il lit les déclarations sans préprocesseur ; mettre les
  déclarations conditionnelles dans des blocs séparés.
- Physique 3D : un hash de forme bruité reconstruisait les corps chaque image (corrigé) ; les corps
  cinématiques doivent être arrêtés quand ils ne bougent plus (corrigé).
- Ne jamais modifier le code de SDL (son CLAUDE.md interdit les contributions IA). Dépendances
  tierces : versions figées, publiées depuis au moins deux semaines.
