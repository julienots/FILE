# Scripts Lua (phases 6 et 7)

Le gameplay s'écrit en **Lua 5.4** : un script est un fichier `.lua` attaché à une entité par le
composant `Script`. Ce guide décrit le modèle d'exécution, l'API complète et ses limites. Tout ce qui
est décrit est couvert par des tests automatisés (`tests/test_script.cpp`, test de jeu sans écran des
modèles, test de bout en bout de l'éditeur).

## Un script

```lua
local Player = {
    -- Valeurs modifiables dans l'inspecteur, par entité (nombres, booléens, textes).
    properties = { speed = 4, name = "Héros" },
}

function Player:onStart()            -- une fois, à la première image où le script tourne
    self.jumps = 0                   -- `self` : la table de cette entité ; ses champs persistent
end

function Player:onUpdate(dt)         -- chaque image (dt en secondes)
    local h = agr.input.axis("horizontal")
    self.entity:translate(h * self.speed * dt, 0, 0)
end

function Player:onFixedUpdate(dt) end            -- au pas fixe (60 Hz), avant la physique
function Player:onCollision(other, began) end    -- contact physique commencé / terminé
function Player:onJointBreak(force) end          -- l'articulation (Joint2D / Joint3D) de cette entité a cassé
function Player:onTrigger(other, began) end      -- entrée / sortie d'un déclencheur
function Player:onDestroy() end                  -- composant retiré, entité détruite, arrêt du jeu
function Player:onClick() end                    -- UIButton de cette entité cliqué
function Player:onValueChanged(v) end            -- UISlider de cette entité modifié
function Player:onAnimationEvent(name) end       -- événement d'un clip de l'Animator
function Player:onStateEnter(name) end           -- la machine à états de l'Animator change d'état

return Player
```

- `self.entity` est l'entité ; les propriétés déclarées sont copiées dans `self` (valeur de l'inspecteur,
  sinon valeur par défaut). Toute fonction de la table est appelable par d'autres scripts :
  `other:script():collect("pièce")`.
- Ordre : par entité, de façon déterministe. `onStart` des nouveaux scripts, puis `onUpdate`. Au pas fixe :
  `onFixedUpdate` des scripts **puis** la physique ; les contacts de ce pas appellent ensuite
  `onCollision` / `onTrigger` des deux entités.
- Un script par entité (composer avec des entités enfants ou `require`).

## Erreurs et sécurité

- Une erreur de compilation ou d'exécution est affichée **une fois** dans la console avec
  `fichier:ligne`, le rappel en cause et l'entité ; ce script est mis en pause pour cette entité, les
  autres continuent. Enregistrer le fichier corrigé le relance.
- Un rappel qui tourne plus de 2 s (boucle infinie) est interrompu avec un message explicite.
- Bac à sable : pas de `io`, `os`, `debug`, `package`, `load`, `loadfile`, `dofile`, `string.dump` ni de
  bytecode précompilé. Bibliothèques disponibles : base, `string`, `table`, `math`, `utf8`, `coroutine`.
- `require("assets://scripts/outils.lua")` exécute un module une fois (via le système de fichiers du
  projet) et renvoie sa valeur ; les appels suivants renvoient la même table.
- Lua est compilé en C++ : une erreur Lua est une exception C++, ce qui garantit la libération des objets
  du moteur en cours d'utilisation dans une fonction de l'API (vérifié sous AddressSanitizer).
- Rechargement à chaud : à l'enregistrement d'un script, les instances gardent leurs champs (`self.*`) et
  utilisent les nouvelles fonctions. Une version qui ne compile pas est refusée (l'ancienne continue).

## API

### Entité (`self.entity`, résultats de `agr.find`, `agr.spawn`, `other`...)

| Méthode | Rôle |
|---|---|
| `isValid()` | `false` si l'entité a été détruite (les autres méthodes lèvent alors une erreur claire) |
| `name()`, `setName(texte)` | nom |
| `position()` → x, y, z ; `setPosition(x, y [, z])` ; `translate(dx, dy [, dz])` | position locale |
| `worldPosition()` → x, y, z ; `forward()` → x, y, z | position monde, direction de l'axe −Z (caméras, lumières) |
| `rotation()` → x, y, z ; `setRotation(x, y, z)` ; `rotate(dx, dy, dz)` | rotation locale en **degrés** (Euler) |
| `scale()` → x, y, z ; `setScale(x [, y, z])` | échelle locale |
| `get(composant, champ)` ; `set(composant, champ, valeur)` | n'importe quel champ réfléchi (voir ci-dessous) |
| `has(composant)`, `add(composant)`, `remove(composant)` | composants par nom (`"SpriteRenderer"`, `"RigidBody2D"`...) |
| `parent()`, `children()` → table, `find(nom)` | hiérarchie (`find` cherche parmi les descendants) |
| `destroy()` | détruit l'entité et ses enfants à la fin de l'image |
| `script()` | la table `self` du script de cette entité, ou `nil` |
| `velocity()`, `setVelocity(...)`, `applyForce(...)`, `applyImpulse(...)`, `setAngularVelocity(...)` | corps physique : 2D (`x, y` ; angulaire en rad/s) ou 3D (`x, y, z`) selon que l'entité a un `RigidBody2D` ou un `RigidBody` / `CharacterController3D` (pour un personnage, `setVelocity` est le mouvement voulu) |
| `isGrounded()`, `groundNormal()` → x, y, z | personnage 3D (`CharacterController3D`) sur un sol praticable |
| `jointValue()` | articulation de l'entité : angle (rad), position de glissière ou longueur (m) ; `nil` sans articulation ([PHYSICS.md](PHYSICS.md#articulations-joints)) |
| `setActive(bool)`, `isActive()` | active / désactive l'entité (et ses enfants) : menus, objets cachés. Désactiver une entité détruit l'instance de son script (`onDestroy`) ; la réactiver en crée une nouvelle (`onStart`, propriétés d'origine) |
| `playSound()`, `stopSound([fondu])`, `isSoundPlaying()` | `AudioSource` de l'entité ([AUDIO.md](AUDIO.md)) |
| `setText(valeur)`, `text()` | `UIText` de l'entité (les nombres sont convertis) ([UI.md](UI.md)) |
| `setParameter(nom, nombre \| booléen)`, `setTrigger(nom)`, `getParameter(nom)`, `playState(nom [, fondu])`, `currentState()` | `Animator` et sa machine à états ([ANIMATION.md](ANIMATION.md)) |

`get` / `set` convertissent : booléens, nombres, textes ; vecteurs et couleurs en tables
`{x=, y=, z=, w=}` (en écriture aussi `{r=, g=, b=, a=}` ou `{1, 2, 3}`) ; rotations en degrés ;
énumérations par nom (`"Orthographic"`) ; références d'entités ; tableaux d'entiers (tuiles).
Exemples : `e:set("SpriteAnimator", "clip", "run")`, `e:get("Camera", "fieldOfView")` (radians, comme le
composant).

### `agr`

| Fonction | Rôle |
|---|---|
| `agr.log(...)`, `agr.warn(...)`, `agr.error(...)` (et `print`) | console de l'éditeur, logcat sur Android |
| `agr.find(nom)` | première entité de ce nom, ou `nil` |
| `agr.spawn([nom [, parent]])` | nouvelle entité (ajouter ensuite ses composants avec `add` / `set`) |
| `agr.instantiate(uri [, parent])` | nouvelle instance d'un prefab (`assets://enemy.agrprefab`) avec ses enfants et ses scripts ; `nil, message` si le prefab manque ([PREFABS.md](PREFABS.md)) |
| `entity:navigateTo(x, y [, z])`, `stopNavigation()`, `navigationStatus()`, `navigationPath()`, `agr.nav.path(...)`, `agr.nav.rebuild()` | déplacement par recherche de chemin (composant `NavAgent`), voir [NAVIGATION.md](NAVIGATION.md) |
| `agr.input.keyDown(t)`, `keyPressed(t)`, `keyReleased(t)` | touches : `"A"`–`"Z"`, `"0"`–`"9"`, `"Space"`, `"Return"`, `"Escape"`, `"Left"`, `"Right"`, `"Up"`, `"Down"`, `"LeftShift"`, `"LeftCtrl"`, `"F1"`–`"F12"`, `"Back"` (Android)... |
| `agr.input.axis("horizontal" \| "vertical")` | −1..1 depuis les flèches, WASD et ZQSD |
| `agr.input.down(action)`, `pressed(action)`, `released(action)`, `value(action)` | **actions** du jeu (`"jump"`, `"move_x"`…) liées au clavier, à la souris, aux manettes et à l'écran tactile ; voir [INPUT.md](INPUT.md) |
| `agr.input.gamepadCount()`, `gamepadDown(bouton [, n])`, `gamepadPressed(bouton [, n])`, `gamepadAxis(axe [, n])` | manettes 1 à 4 ; boutons `"South"`, `"East"`, `"West"`, `"North"`, `"Start"`, `"DpadUp"`… ; axes `"LeftX"`, `"LeftY"`, `"RightX"`, `"RightY"`, `"LeftTrigger"`, `"RightTrigger"` |
| `agr.tr(clé, ...)` | texte traduit dans la langue courante, `{1}`, `{2}`… remplacés par les arguments ; voir [LOCALIZATION.md](LOCALIZATION.md) |
| `agr.locale.get()`, `agr.locale.set(code)`, `agr.locale.list()` | langue courante, changement (mémorisé dans la sauvegarde locale), langues disponibles |
| `agr.input.mouseDown(b)`, `mousePressed(b)`, `mousePosition()` | `b` : 0 gauche, 1 milieu, 2 droit ; position en pixels de fenêtre |
| `agr.input.touchCount()`, `agr.input.touch(i)` → x, y, phase | phase : `"began"`, `"moved"`, `"stationary"`, `"ended"` |
| `agr.input.gestures()` → `{ {type, x, y, sx, sy, dx, dy, scale, vx, vy}, ... }` | **gestes** de cette image : `"tap"`, `"doubleTap"`, `"longPress"`, `"dragBegin"`, `"drag"`, `"dragEnd"`, `"swipe"`, `"pinch"` ; `x, y` position, `sx, sy` départ, `dx, dy` déplacement de l'image (pour `"dragBegin"` : depuis l'appui, le seuil de 14 px compris), `scale` facteur du pincement, `vx, vy` vitesse (pixels/s). La souris (bouton gauche) agit comme un doigt et la molette comme un pincement : tout se teste sur PC. Voir [INPUT.md](INPUT.md#gestes-tactiles) |
| `agr.input.drag()` → dx, dy ; `agr.input.pinch()` → facteur, panX, panY ; `agr.input.tapped()` → x, y, nombre | raccourcis : glissé d'un doigt, pincement à deux doigts (zoom et déplacement), toucher bref de cette image (`nil` sinon) — caméras de stratégie, cartes à poser |
| `agr.screen.size()` → largeur, hauteur | taille de la fenêtre dans les unités du toucher / de la souris |
| `agr.time.delta()`, `fixedDelta()`, `total()`, `frame()` | temps (secondes) |
| `agr.time.now()` | heure réelle en secondes depuis 1970 (gains hors ligne, récompenses quotidiennes) |
| `agr.physics2d.raycast(ox, oy, dx, dy [, distance [, masque]])` | table `{entity, x, y, nx, ny, distance}` ou `nil` ; `masque` : nom de couche, table de noms ou entier |
| `agr.physics2d.gravity()`, `setGravity(x, y)` | gravité 2D (−9,81 m/s² par défaut) |
| `agr.physics3d.raycast(ox, oy, oz, dx, dy, dz [, distance [, masque]])` | `{entity, x, y, z, nx, ny, nz, distance}` ou `nil` |
| `agr.physics2d.layer(nom)` / `agr.physics3d.layer(nom)` → n° ; `.mask(nom ou n°, ...)` → masque | couches de collision nommées dans `assets/physics_layers.json` ([PHYSICS.md](PHYSICS.md#couches-de-collision)) |
| `agr.physics3d.setGravity(x, y, z)` | gravité 3D |
| `agr.audio.play(uri [, options])` → voix ou `nil, message` | options : `volume`, `pitch`, `pan`, `loop`, `bus`, `stream`, `fadeIn`, `x`/`y`/`z` (voix spatiale), `minDistance`, `maxDistance` |
| `agr.audio.stop(voix [, fondu])`, `isPlaying(voix)`, `setVolume(voix, v)`, `setPitch(voix, v)` | contrôle d'une voix |
| `agr.audio.setBusVolume(bus, v)`, `busVolume(bus)`, `setBusMuted(bus, b)`, `busMuted(bus)` | bus `"Master"`, `"Music"`, `"Effects"`, `"Ambient"`, `"Interface"`, `"Voice"` |
| `agr.ui.pointerOverUI()` | vrai si la souris / un doigt est sur l'interface (le gameplay l'ignore alors) |
| `agr.ui.isPressed(entité)` | bouton maintenu (commandes tactiles) |
| `agr.input.accelerometer()` → x, y, z ou `nil` ; `agr.input.gyroscope()` | capteurs de mouvement (m/s², rad/s), `nil` sans capteur |
| `agr.save.set(clé, valeur)`, `get(clé [, défaut])`, `has`, `remove`, `clear`, `flush()` | sauvegarde locale : nombres, textes, booléens, tableaux et tables imbriquées ; écrite automatiquement quand l'application passe en arrière-plan ou se ferme |
| `agr.json.encode(valeur [, joli])`, `agr.json.decode(texte)` | JSON ↔ tables Lua (`nil, erreur` si invalide) |
| `agr.file.read(uri)`, `write(uri, texte)`, `exists(uri)` | fichiers texte : lecture `user://` et `assets://`, écriture dans `user://` seulement |
| `agr.base64.encode(texte)`, `decode(texte)`, `agr.sha256(texte)` | encodage base64, empreinte SHA-256 en hexadécimal (vérifier un fichier, une sauvegarde) |
| `agr.device.platform()`, `isMobile()` | `"Android"`, `"Linux"`, `"Windows"`... |
| `agr.device.vibrate(secondes [, force])`, `canVibrate()` | vibreur du téléphone (sans effet ailleurs) |
| `agr.device.safeArea()` → gauche, haut, droite, bas | marges de l'encoche et des barres système |
| `agr.clone(entité [, parent])` | copie active d'une entité et de ses enfants (composants, scripts) : ennemis, projectiles et cartes à partir d'un **prototype** caché dans la scène ; `parent` : une entité, `false` pour la racine de la scène, rien pour le parent de l'original (son script démarre à l'image suivante) |
| `agr.camera.screenToWorld(x, y [, hauteur])` → x, y, z | point du jeu sous un clic ou un doigt : plan z = 0 pour une caméra orthographique (2D), sinon sol horizontal y = hauteur (0 par défaut) ; `nil` si le rayon le manque |
| `agr.camera.worldToScreen(x, y, z)` → x, y, visible ; `agr.camera.ray(x, y)` → origine, direction | sens inverse (barres de vie au-dessus des unités) et rayon de la caméra (avec `agr.physics3d.raycast`) |
| `agr.loadScene(uri)` | change de scène à la fin de l'image (`"game://scenes/niveau2.agrscene"`) ; dans le player, Retour / Échap ramène à la scène de départ |
| `agr.isServer()` | vrai quand le jeu tourne en serveur dédié (export *Serveur dédié* ou `--server`) : sans écran ni son |
| `agr.loadSceneAsync(uri [, basculer])`, `agr.sceneLoadProgress()` → progression, état [, erreur], `agr.switchScene()` | **chargement en arrière-plan** pour les écrans de chargement : le fichier est lu et décodé sur un autre fil pendant que la scène actuelle continue (animation, barre de progression) ; bascule automatique dès qu'elle est prête, ou avec `agr.switchScene()` si `basculer` vaut `false` ; état `"loading"`, `"ready"`, `"failed"` ou `"none"`. Les textures de la nouvelle scène se chargent ensuite en flux, comme d'habitude. C++ : `Engine::beginSceneLoad`, `sceneLoadState`, `switchToLoadedScene` |
| `agr.loadPack(uri)` | ajoute un paquet de données (`.agrpak` : DLC, mod, patch téléchargé) par-dessus les fichiers du jeu ; renvoie `true` ou `false, erreur` ([EXPORT.md](EXPORT.md)) |
| `agr.ws.*` | client WebSocket (`connect`, `send`, `close`, `state`, rappels `onOpen` / `onMessage` / `onClose`) ; voir [NETWORK.md](NETWORK.md) |
| `agr.http.*` | requêtes HTTP / HTTPS asynchrones : `get`, `post`, `request{...}`, téléchargements, progression, annulation ; voir [NETWORK.md](NETWORK.md) |
| `agr.net.*` | multijoueur en réseau : héberger, rejoindre, envoyer des tables, événements ; voir [NETWORK.md](NETWORK.md) |
| `agr.profile.begin(nom)`, `agr.profile.finish()` | section mesurée dans le profileur de l'éditeur (imbriquable) |
| `agr.time.setScale(s)`, `agr.time.scale()` | vitesse du jeu (ralenti 0,3, pause 0, accéléré 2) ; revient à 1 quand le jeu s'arrête |

### Sauvegarde de partie complète (absente de Godot)

Godot n'a pas de sauvegarde de partie intégrée (chaque jeu écrit la sienne objet par objet). Ici :

```lua
agr.game.save("slot1")        -- toute la scène : entités (y compris créées en jeu), composants, vitesses physiques,
                              -- agr.globals, et ce que rend onSave() de chaque script
agr.game.load("slot1")        -- false si l'emplacement est vide ; la scène sauvée remplace l'actuelle en fin d'image
agr.game.exists("slot1") ; agr.game.delete("slot1")

function Hero:onSave() return { hp = self.hp, sac = self.sac } end   -- l'état propre au script
function Hero:onLoad(d) self.hp, self.sac = d.hp, d.sac end        -- appelé juste après onStart
```

Fichiers : `user://saves/<emplacement>.agrscene` et `.json`. Testé dans un jeu : position, objet créé en
jeu, état du script, variables globales et balle lancée (repart à sa vitesse) sont retrouvés après avoir
tout changé.

### Retour dans le temps, fantômes et replays (absent de Godot)

Composant **`Rewind`** (`seconds` d'historique) : à chaque pas physique, la position, la rotation,
l'échelle et la vitesse physique de l'entité sont gardées.

```lua
agr.rewind.start()               -- le temps recule pour toutes les entités Rewind (leurs scripts attendent)
agr.rewind.setSpeed(2)           -- deux fois plus vite
agr.rewind.stop()                -- elles repartent avec la vitesse qu'elles avaient à cet instant
agr.rewind.available(joueur)     -- secondes d'historique disponibles

-- Fantômes (meilleur tour d'une course), kill-cams, replays :
local tour = agr.rewind.capture(joueur)          -- texte : à garder avec agr.save / agr.file
agr.rewind.playGhost(fantome, tour, true)        -- rejoue le trajet sur une autre entité (true = en boucle)
```

Testé dans un jeu : une balle lancée recule d'une demi-seconde jusqu'à sa position d'alors, puis repart sur
la même trajectoire ; son script ne tourne pas pendant le retour ; le fantôme refait le trajet enregistré.

### Signaux, minuteurs, coroutines, groupes et données globales

Les équivalents des signaux, `await`, `Timer`, groupes et *autoloads* de Godot :

```lua
-- Signaux d'entité : n'importe quel nom, n'importe quels arguments.
coffre:connect("ouvert", function(qui, or_) score = score + or_ end, self.entity)  -- propriétaire facultatif
coffre:emit("ouvert", joueur, 50)        -- rend le nombre de fonctions appelées
-- Signaux déclarés (facultatif) dans le script de l'entité : un nom mal orthographié dans connect / emit,
-- ou un argument du mauvais type, est signalé une fois dans la console ("string?" = facultatif ; "any").
Coffre.signals = { ouvert = {"entity", "number"}, verrouille = {} }

-- Connexions sans code (comme le dock « Signaux » de Godot) : inspecteur > Script > Signaux >
-- « Connecter un signal... » : signal, entité cible, fonction de son script. emit() appelle aussi
-- ces fonctions, avec les arguments du signal (enregistré dans la scène).

-- Bus d'événements global (UI, succès, son...).
agr.events.on("partieFinie", function(gagnant) ... end)
agr.events.emit("partieFinie", "rouge")

-- Minuteurs (secondes) : la fonction rend false pour arrêter un minuteur répété.
agr.after(2, function() porte:destroy() end, self.entity)
local battement = agr.every(0.5, function() clignoter() end, self.entity)
battement:cancel()

-- Coroutines : une suite d'actions qui attend, sans machine à états.
agr.start(function()
  ennemi:set("SpriteRenderer", "color", {1, 0, 0, 1})
  agr.wait(0.2)                                 -- secondes
  agr.waitFrames(1)
  agr.waitUntil(function() return joueur:isValid() == false end)
  local qui = agr.waitSignal(levier, "tire")    -- rend les arguments du signal
end, self.entity):onDone(function() print("fini") end)

-- Groupes (sauvegardés avec la scène, composant Groups aussi éditable dans l'inspecteur).
self.entity:addToGroup("ennemis")
for _, e in ipairs(agr.group("ennemis")) do e:destroy() end

-- Données qui survivent à agr.loadScene (score, inventaire, options) : un « autoload ».
agr.globals.score = (agr.globals.score or 0) + 10
```

- Un **propriétaire** (dernier argument, une entité) arrête le minuteur, la coroutine ou le
  branchement quand il est détruit. À un changement de scène, tout ce qui appartient à ses entités
  s'arrête ; les minuteurs, coroutines et événements sans propriétaire et `agr.globals` restent.
- `agr.wait` et ses variantes ne marchent que dans `agr.start(...)` (message clair sinon). Une erreur
  dans une coroutine ou un minuteur est signalée dans la console et n'arrête que lui.
- Les poignées rendues ont `:cancel()`, `:isDone()` et `:onDone(fonction)`. Ordre : chaque image,
  après tous les `onUpdate` ; ce qui est créé pendant ce passage démarre à l'image suivante.

### Animations interpolées et effets (« game feel »)

Comme les *tweens* de Godot ou DOTween dans Unity : une propriété va de sa valeur actuelle à une
cible en un temps donné, avec une courbe d'accélération.

```lua
-- Un coffre qui s'ouvre en rebondissant, puis disparaît.
agr.tween(coffre, { scale = { 1.3, 1.3, 1.3 } }, 0.25, { ease = "outBack", onDone = function()
    agr.tween(coffre, { alpha = 0 }, 0.4, { onDone = function() coffre:setActive(false) end })
end })
agr.tween(gemme, { position = { 0, 0.3, 0 } }, 0.9, { loop = "yoyo", ease = "inOutSine" })  -- flotte
agr.tween(barre, { uiSize = { 450, 30 } }, 0.25)                                             -- interface
agr.tween(lampe, { ["PointLight.intensity"] = 0 }, 2)                                        -- tout champ réfléchi
```

| Fonction | Rôle |
|---|---|
| `agr.tween(entité, propriétés, secondes [, options])` → id | propriétés : `position`, `scale`, `rotation` (degrés, plusieurs tours possibles), `color`, `alpha` (sprite, image, texte ou maillage), `uiPosition`, `uiSize`, ou `"Composant.champ"` (nombre ou vecteur). Options : `ease` (`linear`, `inQuad`, `outQuad`, `inOutQuad`, `inCubic`, `outCubic`, `inOutCubic`, `inBack`, `outBack`, `outElastic`, `outBounce`, `inOutSine`), `delay`, `loop` (`"yoyo"` ou `"repeat"`, sans fin sauf `times`), `times`, `from` (valeur de départ), `unscaled` (temps réel, pour les menus en pause), `onDone` (fonction). Un tween démarre à l'image suivante. |
| `agr.stopTween(id)`, `agr.stopTweens(entité [, finir])`, `agr.isTweening(entité)` | arrêter (ou finir d'un coup) |
| `agr.fx.burst(x, y, z [, options])` | gerbe de particules unique (impacts, ramassages, explosions), nettoyée seule : `count`, `color`, `endColor`, `speed`, `life`, `size`, `endSize`, `gravity`, `drag`, `spread` (`"sphere"`, `"up"`, `"ring"`), `additive`, `texture` |
| `agr.fx.shake(force [, secondes])` | tremblement de la caméra principale (force 0..1 cumulable, s'atténue) ; la caméra revient exactement à sa place |
| `agr.fx.popup(x, y, z, texte [, options])` | texte qui s'élève d'un point du monde et s'efface (dégâts, « +1 ») : `color`, `size`, `duration`, `rise` |
| `agr.fx.flash(r, g, b [, a, secondes])` | éclair de couleur sur tout l'écran (dégâts, foudre) |
| `agr.fx.fade(alpha [, secondes, r, g, b])` | fondu de l'écran (transitions de niveaux) ; le voile ne bloque pas les clics |
| `agr.fx.hitStop(secondes [, échelle])` | arrêt sur image à l'impact (le jeu tourne à 5 % pendant ce temps réel) |

Les textes flottants et le voile sont dans un canevas d'interface `__fx` créé à la demande ; tout
est remis à zéro quand le jeu s'arrête ou change de scène. Tests : suite `script fx` de
`tests/test_script.cpp`.

## Dans l'éditeur

- *Nouveau script* (explorateur d'assets) crée un modèle commenté ; glisser un `.lua` sur un objet de la
  vue l'y attache (ou *Ajouter un composant › Script*).
- L'inspecteur du composant affiche les erreurs de compilation, les **propriétés déclarées** (modifiables
  par entité, enregistrées dans la scène) et les fonctions définies ; *Ouvrir le fichier* l'ouvre dans
  l'éditeur de texte du système.
- Les scripts ne tournent qu'en **mode Jeu** ; *Pause* les suspend ; *Arrêter* appelle `onDestroy` puis
  restaure la scène telle qu'avant le jeu.

## Éditeur de scripts intégré

Double-cliquer sur un `.lua` dans les assets (ou « Éditer le script » sur le composant Script, ou
Affichage → Éditeur de scripts) l'ouvre dans l'onglet **Script** :

- coloration (mots-clés, chaînes, nombres, commentaires, `agr` / `self`, fonctions) et numéros de
  ligne ; **vérification de syntaxe en direct** (ligne en rouge et message dans la barre) ;
- **autocomplétion** tirée de l'API réellement chargée : `agr.` puis `agr.physics2d.`..., les
  méthodes d'entité après `:` (`self.entity:setPo` → `setPosition`), les champs `self.` du script, les
  mots-clés, bibliothèques Lua et mots du fichier ; les **variables locales** sont suivies :
  `local phys = agr.physics2d` puis `phys.` complète comme `agr.physics2d.`, et
  `local e = agr.find(...)` (ou `self.entity`, `:find`, `:parent`...) propose les méthodes d'entité ; **Tab** complète (sinon insère 4 espaces),
  Échap ferme la liste ;
- indentation automatique après `then`, `do`, `else`, `function(...)`, `{` ;
- colonne **API** : l'arbre de `agr` et des méthodes d'entité, un clic insère le nom ;
- **analyse statique** (après la syntaxe) : les noms globaux lus mais définis nulle part (`slef`, une
  variable locale oubliée) et les chemins `agr.x.y` absents de l'API réellement chargée (`agr.lgo`)
  sont signalés en ambre, ainsi que, dans les méthodes (`function M:f()`), les **champs de `self` lus
  mais jamais définis** dans le script (`self.sped` au lieu de `self.speed` : ni propriété, ni
  `self.x = ...`, ni champ du module), les appels `self:f()` sans fonction `f`, et les **méthodes
  d'entité inconnues** (`self.entity:setPositon`, aussi via `local e = self.entity`). Pas de
  vérification des champs quand ils peuvent venir d'ailleurs (`setmetatable`, `require`,
  `self[k] = v`). Le tout est affiché à sa ligne (gouttière, barre d'état, liste au survol, clic = aller à la
  ligne). L'analyse lit le bytecode compilé de Lua (lignes exactes) ; les scripts des modèles de jeu
  n'en déclenchent aucune (vérifié par le test de bout en bout) ;
- **onglets** : chaque script ouvert a son onglet (astérisque si modifié, texte gardé en mémoire en
  passant d'un onglet à l'autre ; fermer un onglet modifié demande d'enregistrer) ;
- liste **Fonctions...** du fichier (`function a:b(`, `nom = function(`) pour y sauter ; **F12** sur
  un nom va à sa définition, dans le fichier ou dans un autre script du projet (ouvert dans un onglet) ;
- **documentation des fonctions** (comme les commentaires de doc de Godot) : les lignes `--` (ou `---`)
  écrites juste au-dessus d'une fonction sont sa documentation ; quand le curseur est sur le nom d'une
  fonction du fichier, sa signature et la première ligne de sa doc s'affichent sous le code (survol :
  tout le texte), et la liste *Fonctions...* les montre au survol ;
- **Maj+F12 : références** — toutes les utilisations du nom sous le curseur dans tous les scripts du
  projet (mots entiers, hors commentaires et chaînes ; la définition est marquée), un clic ouvre le
  fichier à la ligne ;
- **Ctrl+F** rechercher / remplacer, **Ctrl+Maj+F** rechercher dans tous les scripts ;
- **Ctrl+S** enregistre : le jeu recharge le script à chaud ; un fichier modifié par un éditeur externe
  est relu tant qu'il n'y a pas de modification en cours.

## Typage graduel (annotations)

Comme les types statiques de GDScript, des annotations facultatives permettent à l'éditeur de
signaler les erreurs pendant la frappe. Elles suivent la syntaxe LuaLS / EmmyLua (comprise aussi
par VS Code) et ne changent rien à l'exécution.

```lua
---@param amount number
---@param who? string          -- facultatif (nil accepté) ; aussi number|nil
---@return boolean
local function heal(amount, who) ... end

---@type integer
local lives = 3

heal("dix")   -- 'amount' attend number, reçoit une chaîne
heal(1, 2, 3) -- heal attend 2 argument(s), 3 donné(s)
lives = 2.5   -- 'lives' est de type integer, reçoit un nombre décimal
```

Vérifié : arguments écrits en littéraux, nombre d'arguments, arguments obligatoires manquants,
valeurs retournées, variables locales typées, `@param` sans paramètre correspondant. Types
intégrés : `number`, `integer`, `string`, `boolean`, `table`, `function`, `nil`, `any` (et `int`,
`float`, `bool`, `T[]`, `table<K,V>`, `fun(...)`). Les autres types (`Entity`, alias, types
littéraux comme `"left"|"right"`) et les expressions non littérales ne sont jamais signalés :
chaque avertissement est certain.

Les types se propagent : un paramètre `number` passé à une fonction qui attend une `string`, le
résultat d'une fonction annotée `---@return integer`, `#t + 1` (entier), `x / 2` (décimal),
`a < b` (booléen) ou `"n=" .. n` (chaîne) sont vérifiés comme des littéraux. `a and b` / `a or b`
et les expressions qui contiennent une valeur inconnue ne sont jamais jugées.

### Renommer dans tout le projet

Éditeur de scripts > **Renommer...** (mot sous le curseur) : une fonction / variable ou un signal,
renommé dans tous les scripts, les connexions de signaux et les messages des boutons des scènes et
prefabs, après un aperçu fichier par fichier. Les chaînes, les commentaires et l'API `agr.*` ne
sont pas touchés (renommer `play` laisse `agr.audio.play`).

## Débogueur

*Fenêtre › Débogueur de scripts* ouvre le débogueur Lua intégré :

- **Points d'arrêt** : cliquez sur un numéro de ligne dans la vue du code (point rouge) ; la liste en bas
  permet d'y aller ou de les supprimer. Ils fonctionnent aussi dans les graphes de logique visuelle
  (sur les lignes du Lua généré).
- **Points d'arrêt conditionnels et de journal** (clic droit sur un point d'arrêt de la liste) :
  *Condition* (expression Lua évaluée à cette ligne, `self.hp < 10` : arrêt seulement si elle est vraie ;
  une condition fautive arrête et affiche l'erreur), *Arrêter à partir du passage* N, et *Journal* : un
  **point de journal** écrit `hp = {self.hp}` (expressions entre accolades remplacées par leur valeur)
  dans la console sans arrêter le jeu. Le nombre de passages s'affiche. C++ :
  `ScriptEngine::setBreakpointOptions`, `breakpointHits`.
- **Pause (F6)** pendant le jeu : arrêt sur la prochaine ligne de script exécutée.
- **Arrêt sur erreur** (activé par défaut) : quand un script lève une erreur, le débogueur s'ouvre à
  l'endroit exact de l'erreur, avec les variables intactes, avant qu'elle soit signalée.

Quand un script s'arrête, le jeu est figé et la fenêtre *Script arrêté* montre la ligne courante, la
**pile d'appels** (cliquez un niveau pour voir son code et ses variables), les **variables** locales et
capturées (`self`, paramètres, tables résumées, entités) et des **expressions** évaluées dans le contexte
du niveau choisi (`self.health * 2`, `#self.balls`...). Commandes : *Continuer* (F5), *Pas à pas
principal* (F10), *Pas à pas détaillé* (F11), *Pas à pas sortant* (Maj+F11), *Arrêter le jeu*.

![Débogueur de scripts](images/editor_debugger.png)

Côté moteur, l'API est dans `ScriptEngine` : `setBreakHandler`, `setBreakpoint`, `requestPause`,
`setBreakOnError`, `evaluate`. Sans point d'arrêt ni pas à pas, seul le crochet du chien de garde reste
actif : aucun coût pour le jeu. Les expressions ne modifient pas les variables du script. Tests : cas
`debugger` de `tests/test_script.cpp` et étape du test de bout en bout de l'éditeur.

## Exemples livrés

Dans les projets créés par l'éditeur (`assets/scripts/`) : `platformer_hero.lua` (déplacement, saut avec
détection du sol par rayon, paramètres de la machine à états, boutons tactiles de l'interface, son de
saut, score affiché), `camera_follow.lua`, `collectible.lua` (déclencheur, son), `ball_launcher.lua`
(crée des entités physiques 3D, son de lancer, compteur et curseur de vitesse de l'interface).

## Performances

`onUpdate` de 1 000 entités qui se déplacent : 0,25 à 0,4 ms par image sur la machine de test (~0,3 µs par
appel, y compris l'accès au Transform) ; ~260 Ko de mémoire Lua. Détails : [BENCHMARKS.md](BENCHMARKS.md).

## Limites actuelles

- Analyse statique : noms globaux, chemins `agr.`, champs et méthodes de `self`, méthodes de
  `self.entity` ; pas les types, ni les méthodes des entités obtenues autrement (`agr.find`) ; la complétion suit les variables locales affectées directement
  (`local x = agr...`), pas les valeurs de retour en général ni les tables construites ; « aller à la définition » reconnaît les fonctions par leur nom, sans portée.
- Un script par entité (comme Godot) ; pas de types statiques (Lua 5.4 standard, pas Luau).
- Signaux : l'éditeur souligne (en ambre, avant de jouer) les `self.entity:emit` / `connect` et
  `agr.waitSignal(self.entity, ...)` qui utilisent un signal absent de `signals = {...}` ; les signaux d'autres
  entités et les types d'arguments sont vérifiés à l'exécution (premier `connect` / `emit`) ; un script sans
  déclaration n'est pas vérifié.
