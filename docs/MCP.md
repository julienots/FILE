# Piloter AGR Engine avec une IA (MCP)

L'éditeur AGR contient un serveur **MCP** (Model Context Protocol), le standard que Claude, ChatGPT,
Cursor, VS Code ou Codex utilisent pour appeler des outils. Une fois connectée, l'IA travaille dans
l'éditeur ouvert sous vos yeux : elle crée des scènes et des entités, règle des composants, écrit et
vérifie des scripts Lua, génère des terrains ou des donjons, lance le jeu, appuie sur des touches,
clique sur les boutons du jeu, lit la console et regarde le résultat par capture d'écran.

C'est le même usage que les serveurs MCP de Godot (godot-mcp, GDAI, MCP Toolkit), à une différence
près : chez AGR le serveur est **dans l'éditeur**, rien à installer.

![Le panneau Serveur MCP : état, réglages, accès à distance pour l'app Claude, journal des appels](images/editor_mcp_panel.png)

## Démarrer

Menu **Affichage → Serveur MCP (IA)** (ou la palette de commandes), puis **Démarrer**. Le serveur
écoute sur `http://127.0.0.1:8765/mcp`, uniquement sur votre machine. La case « Démarrer avec
l'éditeur » le relance à chaque ouverture.

En ligne de commande :

```sh
agr_editor MonProjet --mcp               # éditeur + serveur MCP sur le port 8765
agr_editor MonProjet --mcp-port 9000     # autre port
```

## Connecter un client

Le panneau affiche chaque configuration avec un bouton **Copier**, déjà remplie avec le bon port,
le bon chemin et, s'il y en a un, le jeton.

### Claude Code

```sh
claude mcp add --transport http agr-engine http://127.0.0.1:8765/mcp
```

### Claude Desktop

Réglages → Développeur → Modifier la configuration, puis dans `claude_desktop_config.json` :

```json
{
  "mcpServers": {
    "agr-engine": {
      "command": "C:\\AGR\\agr_editor.exe",
      "args": ["--mcp-stdio", "--port", "8765"]
    }
  }
}
```

Claude Desktop lance `agr_editor --mcp-stdio`, un petit relais (stdin / stdout) qui rejoint
l'éditeur ouvert. **Si l'éditeur est fermé, le relais l'ouvre** (avec `--mcp`, et le projet donné
par `--project DIR`). Sous Linux, si le client démarre le relais sans variable `DISPLAY`, ajoutez
`"env": {"DISPLAY": ":0"}` ou ouvrez l'éditeur avant.

### App Claude (téléphone, web) et ChatGPT

Ces deux-là se connectent depuis Internet : une adresse locale ne leur suffit pas. L'éditeur
s'occupe de tout :

1. Onglet **App Claude** (ou **ChatGPT**) du panneau, bouton **Ouvrir l'accès à distance**.
   L'éditeur lance un tunnel HTTPS gratuit (`cloudflared`, sans compte), exige le jeton et
   affiche l'adresse complète `https://<nom>.trycloudflare.com/mcp/<jeton>` avec un bouton Copier.
2. **Claude** : sur claude.ai, Réglages → Connecteurs → Ajouter un connecteur personnalisé, nom
   « AGR Engine », cette adresse, sans authentification. Le connecteur apparaît aussi dans l'app du
   téléphone : activez-le dans une conversation (bouton +, Connecteurs).
   **ChatGPT** : Réglages → Applications et connecteurs → mode développeur → créer un connecteur,
   même adresse, sans authentification.

`cloudflared` doit être installé une fois (gratuit) : `winget install --id Cloudflare.cloudflared`
sous Windows, `brew install cloudflared` sur Mac, ou le binaire des
[versions publiées](https://github.com/cloudflare/cloudflared/releases/latest) sous Linux. S'il
manque, le panneau le dit et affiche la commande.

L'adresse change à chaque ouverture du tunnel : remplacez-la dans le connecteur. Elle contient le
jeton, donc quiconque la connaît pilote l'éditeur : ne la partagez pas, et cliquez sur **Nouveau
jeton** si elle a fuité. L'adresse sans jeton (`…/mcp`) est refusée dès que le jeton est exigé :
à travers un tunnel, toutes les requêtes semblent venir de la machine elle-même, et seul le jeton
écarte les inconnus.

### Autres clients

Tout client MCP qui parle HTTP « streamable » utilise `http://127.0.0.1:8765/mcp` (en-tête
`Authorization: Bearer <jeton>` si le jeton est exigé). Les clients qui lancent une commande
utilisent `agr_editor --mcp-stdio --port 8765 [--token T] [--project DIR]`.

## Ce que l'IA peut faire (46 outils)

Les entités se désignent par leur id (16 caractères hexadécimaux, donné par `scene_tree`), leur
chemin (`Niveau/Ennemis/Gobelin`) ou leur nom s'il est unique. Les champs des composants viennent
de la réflexion du moteur : l'IA voit et règle les mêmes champs que l'inspecteur.

**Projet et scènes**

| Outil | Ce qu'il fait |
|---|---|
| `editor_state` | Current project, open scene, unsaved changes, play state, selection, scene tabs and undo history |
| `open_project` | Opens an AGR project folder (the one containing project.agrproject) in the editor |
| `create_project` | Creates a new AGR project from a template and opens it |
| `list_scenes` | Scene files (.agrscene) of the project |
| `open_scene` | Opens a scene file of the project (unsaved changes of the current scene stay in its tab) |
| `new_scene` | Opens a new unsaved scene in a new tab, built from a template (default: the empty one matching the project) |
| `save_scene` | Saves the open scene (to its file, or to `path` = save as) |

**Entités et composants**

| Outil | Ce qu'il fait |
|---|---|
| `scene_tree` | Outline of the open scene: one line per entity with its id and components, children indented |
| `find_entities` | Entities whose name contains `name` (case-insensitive) and/or that have `component` |
| `get_entity` | Every component of an entity with all its field values (or only `components`) |
| `create_entity` | Creates an entity like the editor's Create menu (kind gives it ready-made components: Cube has a mesh, PointLight a light...), optionally named, parented, placed, with extra components and field values |
| `delete_entities` | Deletes entities and their children |
| `duplicate_entity` | Duplicates an entity with its children; returns the copy's id |
| `set_parent` | Moves an entity under another one (keeps its world placement), or to the root with parent null |
| `rename_entity` | Renames an entity |
| `select` | Selects entities in the editor (the user sees them highlighted); focus moves the camera onto them |
| `list_component_types` | Components that can be added, by category |
| `add_component` | Adds a component (with optional field values) |
| `remove_component` | Removes a component from an entity |
| `set_fields` | Change les valeurs des champs d'un composant (position, couleur, masse...) |
| `instantiate_asset` | Places an asset in the scene: a 3D model (.glb .gltf .obj .fbx), a prefab (.agrprefab) or an image as a sprite (.png .jpg) |

**Fichiers et scripts**

| Outil | Ce qu'il fait |
|---|---|
| `list_files` | Files of the project under a folder (default assets/), with sizes |
| `read_file` | Reads a text file of the project (Lua script, shader, scene, material, JSON...) |
| `write_file` | Creates or replaces a text file of the project (Lua script, shader, material...) |
| `check_script` | Compiles a Lua script without running it: syntax errors, and reads of undefined globals (typos such as `slef`) |
| `lua_api` | Reference of the Lua scripting API and of every component |

**Jouer et tester**

| Outil | Ce qu'il fait |
|---|---|
| `play` | Starts the game in the editor (scripts, physics, animation run) |
| `stop` | Stops the game and restores the scene as it was before play |
| `send_input` | Playtesting: holds keys in the running game (as if pressed on the keyboard) for a duration, then releases them, so scripts and input actions react |
| `click_ui` | Playtesting: clicks a button (or any UI element) of the running game, exactly as a player's click: its onClick and the button's target message run |
| `pointer` | Clique, maintient ou glisse à une position de la vue du jeu (0..1), comme un joueur à la souris : viser, glisser un curseur, balayer |
| `script_state` | Lit les variables `self` du script d'une entité pendant la partie, et peut les changer pour tester un cas (vie basse, phase de boss) |
| `damage` | Frappe une entité comme une arme : invulnérabilité, armure, recul, vacillement, mort en ragdoll, casse |
| `console_log` | Recent editor / game log lines (script errors, warnings, prints) |
| `screenshot` | Image of the scene view (or the whole editor window) as the user sees it now |
| `set_camera` | Points the scene view camera: at an entity (focus) or a target with distance and angles |

**Historique**

| Outil | Ce qu'il fait |
|---|---|
| `undo` | Undoes the last change(s), yours or the user's (steps default 1) |
| `redo` | Redoes undone changes (steps default 1) |

**Génération procédurale et animation**

| Outil | Ce qu'il fait |
|---|---|
| `generate_terrain` | Generates a terrain relief (presets: plains, hills, mountains, island, canyons, dunes) with erosion and automatic painting |
| `build_dungeon` | Generates a connected dungeon (rooms, corridors, doors, start, exit, enemy and treasure markers) on a GridMap (3D) or a Tilemap (2D) |
| `scatter` | Spreads copies of an asset (model, prefab, or the built-in cube / sphere) over a terrain with a minimum spacing, avoiding steep slopes and holes |
| `wfc_fill` | Refills a Tilemap by wave function collapse: learns which tiles may touch from what is painted, then generates a new layout that follows the same rules |
| `setup_control_rig` | Adds a motion-driven leg rig to a character (feet planted on the ground, no foot sliding, pelvis and lean follow the motion): finds the bones by name (Mixamo, Rigify, Unreal, French) and applies a preset |

**Mécaniques de jeu**

| Outil | Ce qu'il fait |
|---|---|
| `setup_character` | Fait d'une entité un personnage jouable en un appel : capsule, traversée (dash, course sur les murs, rebords, nage, grappin), vie, combos de mêlée et ragdoll construit sur son squelette. `player: false` pour un PNJ piloté par script |
| `make_destructible` | Rend un objet cassable en vrais morceaux convexes (choc, dégâts ou script) |
| `gameplay` | Progression du jeu : variables, inventaire, quêtes, dialogue. Lit tout l'état, ou le change (donner un objet, finir une quête, choisir une réplique) |

## Garanties

- **Une étape d'annulation par appel.** Tout ce qu'un outil change (y compris un fichier écrit) se
  défait avec Ctrl+Z, sous le nom « IA : … » dans l'historique. Un appel qui échoue à mi-chemin ne
  laisse aucune trace.
- **Pas de modification pendant le jeu.** En mode lecture, les outils d'édition refusent (les
  changements seraient perdus à l'arrêt) ; `send_input`, `pointer`, `click_ui`, `script_state`,
  `damage`, `gameplay`, `get_entity`, `console_log` et `screenshot` servent à tester.
- **Les fichiers restent dans le projet.** Chemins relatifs, `project://` ou `assets://` ; les
  chemins absolus et ceux qui sortent du dossier (`..`) sont refusés.
- **Erreurs lisibles.** Un argument invalide renvoie la liste des valeurs possibles (types
  d'entités, préréglages, touches), pour que l'IA se corrige seule.
- **Journal.** Le panneau liste chaque appel (heure, outil, résultat) ; survoler une ligne montre
  les arguments.

## Sécurité

- Le serveur n'écoute que sur `127.0.0.1`. Il refuse de démarrer sur le réseau sans jeton.
- Les requêtes venant d'une page web (en-tête `Origin` qui n'est pas local) sont refusées : un site
  ouvert dans votre navigateur ne peut pas piloter l'éditeur. Seul un jeton valide les autorise.
- Le jeton (32 caractères aléatoires) est comparé en temps constant. Il est masqué dans les
  réglages du panneau, mais en clair dans les commandes à copier : ne faites pas de capture d'écran
  de cet onglet.

## Protocole

- MCP **2026-07-28** (sans état : `server/discover`, version dans `_meta` de chaque requête,
  en-têtes `MCP-Protocol-Version`, `Mcp-Method` et `Mcp-Name` vérifiés), et les versions à poignée
  de main **2025-11-25, 2025-06-18, 2025-03-26 et 2024-11-05** (`initialize`) pour les clients
  plus anciens.
- Transport HTTP « streamable » (réponses JSON), et stdio par le relais.
- Méthodes : `server/discover`, `initialize`, `ping`, `tools/list`, `tools/call`,
  `resources/list` et `prompts/list` (vides), `logging/setLevel`.

## Vérifié

- 11 cas de test dans `tests/test_mcp.cpp` : les deux générations du protocole, les erreurs, le
  serveur HTTP sur un vrai socket (origines, jeton, 405, 404), le relais stdio, chaque famille
  d'outils, l'annulation, les touches et les clics en jeu.
- Le test automatique de l'éditeur (`--smoke-test`) démarre le serveur, crée une entité et
  reçoit une capture par le protocole dans le vrai éditeur.
- Avec le **SDK MCP officiel** (Python, `mcp` 2.3), contre l'éditeur lancé : connexion HTTP en
  2026-07-28, les 40 outils listés et appelés, terrain de montagnes généré et capturé, relais stdio
  qui ouvre l'éditeur lui-même, et une partie jouée par l'IA (lancement, clic sur « Jouer »,
  touche Droite tenue 1,2 s : le héros avance de 7,2 m).

Terrain de montagnes généré, peint et capturé par l'IA en trois appels :

![Montagnes générées par l'IA](images/mcp_terrain_by_ai.png)

Partie lancée par l'IA, qui a cliqué sur « Jouer » (l'écran d'histoire du platformer s'affiche) :

![Test en jeu par l'IA](images/mcp_playtest.png)

## Limites

- Pas de clic à une position de l'écran ni de glisser : `click_ui` vise un élément par son nom.
- Les captures montrent la vue de scène avec ses aides (grille, gizmo) ; la vue jeu s'obtient en la
  passant en « Vue jeu ».
- Les appels longs (érosion sur un grand terrain) bloquent l'éditeur pendant leur durée.
- Pas encore de ressources ni d'invites MCP, ni de notifications de progression.
