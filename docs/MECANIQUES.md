# Mécaniques de jeu

Ce document décrit les mécaniques prêtes à l'emploi d'AGR Engine. Ce sont des composants qu'on pose
sur une entité et qu'on règle dans l'inspecteur. Elles se pilotent aussi en Lua et par l'IA
(serveur MCP). Elles couvrent la traversée, la destruction, le ragdoll, le combat et la progression
(variables, inventaire, quêtes, dialogues).

Pour aller vite, l'outil MCP `setup_character` pose d'un coup traversée, vie, combat et ragdoll sur
un personnage. On peut aussi le faire à la main dans l'inspecteur : `CharacterController3D`, puis
`Traversal3D`, `Health3D`, `Combat3D` et `Ragdoll3D`.

## Traversée (`Traversal3D`)

Ce composant se pose sur un `CharacterController3D`. Il gère :

- **Saut** : temps de coyote, mémoire du saut pressé juste avant l'atterrissage, hauteur variable
  (relâcher tôt coupe le saut) et chute plus lourde que la montée.
- **Dash** : au sol et en l'air (`airDashes`), invulnérable pendant le dash
  (`dashInvulnerable`). Le combat lit cette invulnérabilité, donc un dash bien placé esquive les
  coups.
- **Course sur les murs et saut mural** : `wallRunMaxTime` limite la durée et le même mur ne se
  reprend pas tout de suite.
- **Rebords** : le personnage s'accroche, se déplace le long du rebord, puis grimpe (`climbUpTime`)
  ou se laisse tomber (`descend`).
- **Nage** : le personnage flotte à `floatDepth`, plonge avec `descend` et suit le courant d'un
  `WaterVolume3D`.
- **Grappin** : la corde est tenue en longueur (pendule), `run` l'enroule. On vise avec la caméra,
  un peu au-dessus du centre de l'écran.

Avec `autoInput`, le composant lit les actions `move_x`, `move_y`, `jump`, `run`, `dash`,
`grapple` et `descend`. Les touches par défaut sont :

| Action | Clavier et souris | Manette |
|---|---|---|
| Sauter | Espace | A (bas) |
| Courir | Shift | stick gauche (clic) |
| Dash | F | B (droite) |
| Grappin | E ou clic droit | RB |
| Descendre | C | LB |

Pour un PNJ, désactive `autoInput` et écris les champs `inputMove`, `inputJump` et les autres depuis
un script. Le champ `mode`, en lecture seule, donne l'état courant : `Grounded`, `Airborne`,
`Dashing`, `WallRunning`, `LedgeHanging`, `Climbing`, `Swimming` ou `Grappling`.

## Destruction (`Destructible3D`)

L'objet se casse en vrais morceaux convexes (fracture de Voronoï) dans trois cas :

- un choc plus rapide que `breakSpeed` ;
- sa vie (`maxHealth`) tombe à 0 sous les coups ;
- un script met `breakNow` à vrai.

La forme vient du `DynamicMesh`, de la forme intégrée du `MeshRenderer` (cube, sphère), du modèle
ou, à défaut, du `Collider` boîte. Les morceaux héritent du matériau et de la vitesse du choc, avec
`explosion` en plus. `clusterAtImpact` fait des éclats plus petits autour du point d'impact. Les
morceaux rétrécissent puis disparaissent après `debrisLifetime`, et 400 morceaux au plus existent en
même temps.

L'objet d'origine est désactivé, pas supprimé. L'arrêt du jeu dans l'éditeur le remet en place.

## Ragdoll (`Ragdoll3D`)

Au lancement du jeu, le composant génère 12 capsules sur le squelette humanoïde placé sous
l'entité. Ces pièces n'existent que pendant la partie et ne sont jamais enregistrées avec la scène.
`setup_character` vérifie à l'avance que le squelette est reconnu. Les os sont reconnus par leur nom (Mixamo, Rigify, Unreal ou français). Les genoux et
les coudes sont des charnières qui ne plient que dans le bon sens. Les autres articulations sont des
cônes avec torsion.

| Mode | Comportement |
|---|---|
| `Animated` | L'animation commande. Un coup bascule un instant en `Powered`. |
| `Ragdoll` | Le corps est inerte (mort, chute). |
| `Powered` | Le corps suit l'animation avec la force `strength`. Un coup le fait vaciller, puis il se rétablit en `hitRecover` secondes. |

Avec `autoGetUp`, le personnage se relève une fois au repos. Le moteur repose alors l'animation en
`blendTime` secondes, et la capsule revient sous le bassin.

## Combat

### `Health3D` : la vie

| Réglage | Effet |
|---|---|
| `team` | Une même équipe non nulle ne se blesse pas. |
| `armor` | Retire un montant fixe à chaque coup. |
| `damageScale` | Multiplie les dégâts : point faible au-dessus de 1, boss en dessous. |
| `invulnerableAfterHit` | Secondes d'invulnérabilité après un coup, pour éviter les coups multiples. |
| `poise` | Un coup d'au moins cette valeur fait vaciller (0 = chaque coup). Le personnage perd le contrôle pendant `staggerTime` et garde son recul. |
| `knockbackScale` | Échelle du recul (0 = inamovible). |
| `regenPerSecond` | Régénération, après `regenDelay` secondes sans dégâts. |
| `onDeath` | `Ragdoll` (corps inerte, ou désactivation sans ragdoll), `Deactivate`, `Destroy` ou `None`. |

### `Combat3D` : les combos de mêlée

Le combo s'écrit en texte, par exemple `"jab 8, cross 10, hook 14, uppercut 22"` : un nom puis des
dégâts par coup. Le dernier coup est le **finisher** : dégâts et recul sont multipliés par
`finisherScale` et il projette en l'air (`launch`).

Chaque coup suit trois phases :

1. **Windup** : préparation, avec une fente en avant (`lunge`).
2. **Active** : une sphère de rayon `radius` placée `reach` m devant touche chaque cible une seule
   fois.
3. **Recovery** : récupération.

Un appui pendant un coup est mis en mémoire (`inputBuffer`) et enchaîne dès la fin du coup. Un
appui dans les `comboWindow` secondes après la fin d'un coup passe au coup suivant. Plus tard, le
combo repart du premier coup. Un coup qui touche ralentit le temps un instant (`hitstop`, doublé
sur un finisher ou un coup mortel).

Pour l'animation, chaque coup déclenche le trigger `animTrigger` de l'Animator, règle le float
`stepParameter` (numéro du coup) et joue l'état qui porte le nom du coup s'il existe.

Le joueur attaque avec l'action `attack` : clic gauche, J ou X/Carré à la manette. Un PNJ désactive
`autoInput` et met `attack` à vrai depuis son script.

### `Hitbox3D` : pièges, armes et projectiles

Tant qu'il est actif, ce composant blesse tout ce qui touche sa sphère. Il refrappe la même cible
toutes les `rehit` secondes (0 = une seule fois). Avec `destroyOnHit`, il disparaît au premier coup,
comme un projectile. `owner` crédite l'attaquant et n'est jamais touché.

### Ce que fait un coup

Un coup passe ces étapes, dans l'ordre :

1. Il trouve qui le reçoit : pièce de ragdoll, entité ou ancêtre portant `Health3D` ou
   `Destructible3D`.
2. Il est bloqué par une même équipe, un dash invulnérable ou l'invulnérabilité après un coup.
3. Il applique les dégâts après armure et échelle.
4. Il pousse la cible : un personnage reçoit une vitesse, un corps dynamique une impulsion, un
   ragdoll une impulsion au point d'impact.
5. Il fait vaciller la cible si le coup dépasse `poise`.
6. À 0 de vie, la mort suit `onDeath`, et un objet `Destructible3D` se casse.

Chaque coup publie un `Damage3DEvent` sur le bus d'événements.

## Progression : variables, inventaire, quêtes et dialogues

La progression est un seul état partagé par tous les scripts. Il se sauvegarde en un instantané
JSON (`agr.gameplay.snapshot()`). L'arrêt du jeu dans l'éditeur repart d'une nouvelle partie, mais
les objets, les quêtes et les dialogues chargés restent chargés.

Les fichiers de données sont en JSON, placés par exemple dans `assets/data/`.

```json
{"format": "agr.items", "version": 1, "items": [
  {"id": "potion", "name": "Potion", "type": "consommable", "maxStack": 10, "weight": 0.3, "value": 12},
  {"id": "sword", "name": "Épée", "type": "arme", "slot": "weapon", "weight": 3.5, "value": 80}]}
```

```json
{"format": "agr.quests", "version": 1, "quests": [
  {"id": "wolves", "title": "Les loups", "prerequisites": "level >= 2", "rewards": "gold += 50",
   "objectives": [{"id": "kill", "text": "Chasser 3 loups", "kind": "counter", "target": 3},
                  {"id": "pelt", "text": "Garder une peau", "optional": true}]}]}
```

```json
{"format": "agr.dialogue", "version": 1, "start": "hi", "nodes": [
  {"id": "hi", "type": "line", "speaker": "Forgeron", "text": "Une lame ?", "next": "ask"},
  {"id": "ask", "type": "choice", "choices": [
    {"text": "Acheter (30)", "condition": "gold >= 30", "effects": "gold -= 30", "next": "give"},
    {"text": "Partir", "next": "bye"}]},
  {"id": "give", "type": "event", "event": "give", "argument": "sword", "next": "bye"},
  {"id": "bye", "type": "end"}]}
```

Les conditions et les effets utilisent les variables du jeu :

- conditions : `gold >= 10 and not met_king`, `quest.wolves == "completed"` ;
- effets : `gold -= 10; met_king = true`.

Une quête terminée applique ses récompenses une seule fois. Les nœuds `branch` aiguillent selon une
condition, et les nœuds `event` appellent `onDialogueEvent` dans les scripts. Les répliques dont la
condition échoue sont affichées grisées. `agr.dialogue.showDisabled(false)` les cache à la place.

Le panneau *Affichage → Progression du jeu* de l'éditeur montre cet état en direct et permet de le
modifier : variables éditables, objets à donner ou équiper, quêtes à démarrer, faire avancer ou
finir, dialogues à jouer réplique par réplique.

## En Lua

```lua
agr.items.load("assets://data/items.json")
agr.quests.load("assets://data/quests.json")
agr.dialogue.load("forgeron", "assets://data/forgeron.json")

agr.vars.set("gold", 45)            agr.vars.add("gold", 5)       agr.vars.get("gold")
agr.vars.check("gold >= 30")        agr.vars.apply("met_smith = true")

agr.inventory.add("potion", 3)      agr.inventory.remove("potion")  agr.inventory.count("potion")
agr.inventory.has("key_red")        agr.inventory.equip("sword")    agr.inventory.equipped("weapon")
agr.inventory.slots()               agr.inventory.weight()          agr.items.get("sword").name

agr.quests.start("wolves")          agr.quests.progress("wolves", "kill", 1)
agr.quests.progressAll("kill")      agr.quests.state("wolves")      agr.quests.list("active")

agr.dialogue.start("forgeron")      local d = agr.dialogue.current() -- speaker, text, options
agr.dialogue.advance()              agr.dialogue.choose(1)          agr.dialogue.active()

agr.combat.damage(cible, 25, { attacker = self.entity, knockback = 4, launch = 2 })
agr.combat.heal(self.entity, 10)    agr.combat.health(self.entity)   agr.combat.isDead(cible)

local save = agr.gameplay.snapshot()   agr.gameplay.restore(save)   agr.gameplay.reset()
```

Les fonctions suivantes sont appelées sur les scripts quand l'événement se produit :

```lua
function Ennemi:onDamaged(amount, attacker, killed) end
function Ennemi:onDeath(attacker) end
function Heros:onHit(target, amount, killed) end          -- sur l'attaquant
function Jeu:onQuestEvent(kind, quest, objective, progress, target) end
-- kind : available, started, progressed, objectiveCompleted, completed, failed
function Jeu:onDialogueEvent(event, argument) end
```

## Par l'IA (MCP)

| Outil | Rôle |
|---|---|
| `setup_character` | Pose un personnage complet. |
| `make_destructible` | Rend un objet cassable. |
| `gameplay` | Lit et modifie la progression. |
| `damage` | Frappe une entité. |
| `script_state` | Lit et modifie les variables d'un script pendant la partie. |
| `pointer` | Clique ou glisse dans la vue du jeu. |

Voir [MCP.md](MCP.md).

## Limites connues

- **Combat** : la zone de frappe est une sphère par coup. Il n'y a ni hitbox suivant l'arme
  image par image, ni parade ni contre.
- **Ragdoll** : il cible les humanoïdes. Les quadrupèdes et les créatures ne sont pas reconnus.
- **Traversée** : la course sur les murs et les rebords supposent des murs à peu près verticaux.
  L'escalade libre d'une paroi n'existe pas.
- **Progression** : un seul inventaire (celui du joueur). Les coffres et les marchands se font en
  script, avec des variables.
