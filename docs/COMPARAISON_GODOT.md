# AGR ENGINE face à Godot 4 — comparaison par élément

État au 14 décembre 2026 (branche `claude/epic-mayer-w7bpwf`, 86 000 lignes C++ dans `engine/` et
`editor/`, 476 cas de test). Référence : Godot 4, version stable actuelle, **sans addons**.

## Méthode

Pour chaque élément, le pourcentage dit **quelle part de ce que Godot fournit en natif AGR fournit
aussi, à qualité comparable**. 100 % = parité. Au-delà de 100 %, AGR fait plus que Godot en natif
(Godot oblige alors à passer par un addon). C'est une **estimation par inventaire des
fonctions** (code et tests d'AGR, documentation de Godot), pas un banc d'essai : aucune mesure de
performance n'a été faite côte à côte, et AGR n'a jamais tourné sur un vrai téléphone.

## Tableau

| Élément | AGR / Godot | Ce qu'AGR a | Ce qui manque face à Godot |
|---|---:|---|---|
| Architecture (scène, ECS, réflexion, sérialisation, prefabs, plugins, jobs) | **90 %** | ECS + réflexion qui génère l'inspecteur, prefabs imbriqués, VFS, paquets, plugins | pas d'équivalent des signaux et des ressources partagées de Godot ; moins d'outils autour de l'arbre de scène |
| Rendu 2D | **75 %** | sprites, lots, tilemaps, lumières et ombres 2D, parallaxe, particules | shaders de canvas plus limités, pas de champ de distance 2D, moins de nœuds 2D |
| Rendu 3D | **65 %** | PBR, ombres en cascades, IBL, HDR, bloom, SSAO, SSR, TAA, profondeur de champ, flou de mouvement, brouillard, décalcomanies, sondes de réflexion, LOD, occlusion, instanciation, Vulkan + OpenGL / GLES | **aucune illumination globale** (Godot : SDFGI, VoxelGI, lightmaps), pas de brouillard volumétrique, pas d'upscaling FSR |
| Shaders | **70 %** | langage `.agrshader`, aperçu en direct, graphe de shaders | éditeur visuel de Godot plus riche, moins de fonctions intégrées |
| Physique 2D (Box2D) | **85 %** | corps, formes, couches, articulations, requêtes | pas de contrôleur de personnage 2D dédié |
| Physique 3D (Jolt, comme Godot 4.4+) | **90 %** | corps, couches, 7 articulations dont *swing-twist* (ragdoll), contrôleur de personnage, corps mous (tissus, gelées), véhicules, formes maillage | moins d'outils d'éditeur (génération automatique de ragdoll) |
| Animation | **75 %** | clips, machine à états, mélanges 1D / 2D, couches et masques, IK 2D / 3D avec limites, squelettes 2D / 3D, *morph targets*, *root motion* | pas de retargeting, pas d'annulation globale dans l'éditeur d'animation, morph targets mélangés sur le CPU |
| **Control rig selon le mouvement** | **130 %** | pieds plaqués au sol (terrain, physique), **verrouillage des pieds** anti-glisse, contact lu dans le mouvement, bassin, genoux orientés par la pose, inclinaison dans l'accélération et les virages, configuration automatique, état en direct | Godot 4 a des modificateurs de squelette (regard, IK, os à ressort avec collisions) mais **rien de natif** pour l'adaptation au sol, le verrouillage ni l'inclinaison ; en revanche les os à ressort d'AGR n'ont pas encore de collisions |
| Bruits | **85 %** | Perlin 2D / 3D, FBM, ridged, billow, Worley, déformation de domaine, déterministes | Godot (`FastNoiseLite`) a aussi Simplex et Value, et des textures de bruit prêtes à l'emploi |
| **Outils de génération procédurale** | **200 %** | terrain à préréglages, érosion hydraulique et thermique, peinture automatique, donjons BSP, WFC, dispersion de Poisson, dans un panneau avec annulation et en Lua | Godot n'en fournit aucun en natif (addons seulement) ; AGR n'a pas de monde infini par morceaux ni de graphe de nœuds |
| **Terrain** | **150 %** | terrain natif : sculpture, peinture 4 couches, trous, import de heightmap, génération | Godot n'a pas de terrain natif (addon Terrain3D) ; AGR limité à 1025² par terrain |
| Scripting | **50 %** | Lua avec autocomplétion et erreurs en direct, logique visuelle, API documentée | Godot : GDScript intégré, C#, GDExtension, **débogueur pas à pas**, rechargement à chaud |
| Éditeur | **60 %** | une vingtaine de panneaux, docking, palette de commandes, historique, profileur, aperçu mobile, mode tactile | Godot : débogueur distant, arbre de scène du jeu en cours, éditeurs spécialisés plus aboutis, des années d'usage réel |
| Interface de jeu | **60 %** | 17 widgets (boutons, listes, onglets, champs de saisie, défilement, dialogues...), thèmes, mises en page, texte bidirectionnel | Godot : ~40 contrôles, conteneurs plus complets, texte enrichi, éditeur de thèmes |
| Audio | **60 %** | bus, mixeur, réverbération, effet Doppler, son spatial | Godot : une quinzaine d'effets de bus, flux générés, enregistrement micro |
| Navigation | **75 %** | A* sur grille 2D, navmesh Recast / Detour, agents | Godot : évitement entre agents plus complet, liens de navigation, navmesh 2D |
| Réseau | **55 %** | sessions UDP chiffrées, réplication, HTTP, UPnP | Godot : RPC de haut niveau, `MultiplayerSpawner` / `Synchronizer`, ENet, WebSocket, WebRTC |
| Export | **40 %** | Linux, Windows x64, Android (APK, AAB, signature, ETC2) | **pas d'iOS, de macOS ni de Web** ; jamais validé sur un appareil Android réel |
| Pipeline d'assets | **70 %** | import glTF, OBJ, FBX, vignettes, compression ETC2 | Godot : préréglages de réimport, import direct des fichiers Blender |
| Localisation | **80 %** | tables de traduction, pluriels, texte bidirectionnel | Godot : import gettext (`.po`) et extraction automatique des chaînes |
| Documentation | **55 %** | 33 guides en français, référence API générée, tutoriels 2D / 3D | Godot : documentation exhaustive, traduite, des milliers d'exemples |

## Score global

Moyenne pondérée par l'importance de chaque élément pour sortir un jeu (rendu 3D, éditeur et
scripting pèsent le plus) :

- **70 %** de Godot en bornant chaque élément à 100 % (ce qu'AGR fait en plus ne compense pas ce qui manque) ;
- **74 %** sans borner.

## Pilotage par une IA (MCP)

Godot n'a **pas de serveur MCP natif** : il faut un addon. La colonne compare AGR au meilleur
serveur Godot pour chaque capacité, d'après leur documentation publique (Coding-Solo/godot-mcp,
GDAI MCP, Godot MCP Toolkit), pas d'après un essai côte à côte.

| Capacité | AGR / Godot + addon | Détail |
|---|---:|---|
| Installation | **150 %** | intégré à l'éditeur, un bouton ; Godot : Node.js ou un addon à installer et configurer |
| Scènes, entités, composants | **110 %** | création, hiérarchie, tous les champs par réflexion ; une étape d'annulation par appel (les addons Godot ne regroupent pas l'annulation) |
| Scripts | **90 %** | écriture, vérification syntaxique et des globales mal tapées, référence de l'API ; Godot : GDScript plus connu des IA |
| Lancer, lire les erreurs | **100 %** | jeu dans l'éditeur, console filtrable avec curseur |
| Captures d'écran | **100 %** | vue de scène ou fenêtre, attend les images demandées |
| Tester en jouant (touches, clics) | **85 %** | touches tenues, clics sur les boutons du jeu ; MCP Toolkit sait aussi cliquer à une position et lire l'état du jeu pendant la partie (AGR le lit aussi, par `get_entity`) |
| Génération procédurale, control rig | **200 %** | terrain, donjon, WFC, dispersion, rig des jambes en un appel ; rien d'équivalent côté Godot |
| ChatGPT et clients distants | **100 %** | jeton + tunnel, documenté dans le panneau |
| Choix et maturité | **30 %** | un seul serveur, testé avec le SDK officiel mais pas encore par des utilisateurs ; Godot : six serveurs, des milliers d'utilisateurs |

En moyenne simple : **~107 %** de ce qu'offre Godot avec le meilleur addon, et une intégration
plus serrée (annulation, panneau, relais qui ouvre l'éditeur). Ce poste n'entre pas dans le score
global ci-dessus, qui ne compte que ce qui sert à sortir un jeu.

## Hors moteur : là où l'écart est le plus grand

| Élément | AGR / Godot | Pourquoi |
|---|---:|---|
| Maturité et validation sur le terrain | **~15 %** | aucun jeu publié, aucun essai sur téléphone réel, un seul développeur ; Godot : des milliers de jeux sortis |
| Écosystème (addons, bibliothèque d'assets, communauté, tutoriels) | **~2 %** | rien d'équivalent à l'Asset Library ni à la communauté de Godot |

## Où AGR passe devant

1. **Animation plaquée au sol** : un personnage importé marche sur un terrain accidenté sans glisser,
   avec un clic de configuration. Dans Godot il faut l'écrire soi-même ou trouver un addon.
2. **Génération procédurale intégrée à l'éditeur** : terrain érodé, donjon jouable, WFC et
   dispersion d'objets sans rien installer.
3. **Terrain natif**.
4. **Éditeur utilisable sur tablette Android** (mode tactile), en plus de l'ordinateur.
5. **IA intégrée** : Claude ou ChatGPT pilote l'éditeur sans addon, chaque action s'annule.

## Priorités pour réduire l'écart

1. Tester sur un vrai téléphone Android (bloquant pour toute sortie).
2. Illumination globale (lightmaps précalculées d'abord : le plus utile sur mobile).
3. Débogueur Lua pas à pas et rechargement à chaud.
4. Export Web (WebGL 2 / WebAssembly), puis iOS.
5. Collisions des os à ressort, retargeting d'animation.
