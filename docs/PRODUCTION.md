# Produire et tester un jeu avec AGR

Les commandes supposent que le dossier contenant `agr_editor` et `agr_player` se trouve dans le PATH. Utilisez l’éditeur de bureau, ses ressources et le lecteur construits à partir de la même révision. Les anciens APK et modèles Android conservent les fonctions de leur révision.

## Exporter un jeu Web 2D depuis un ordinateur ou Android

1. Créez un projet avec **Duel de cartes**, cristaux, ferme, gestion de boutiques ou défense de tours. Enregistrez les modifications des scènes et des scripts.
2. En mode édition, choisissez **Fichier → Exporter Web 2D (.zip)**. Le paquet démarre sur la scène initiale et inclut les scènes 2D liées.
3. Choisissez un fichier avec l’extension `.zip` dans le sélecteur système. Sur Android le sélecteur peut demander de saisir le nom complet.
4. Décompressez l’archive et ouvrez `web/index.html` sur ordinateur, ou placez le contenu du dossier `web` sur un hébergement statique. Le jeu inclut le lecteur Lua et ses ressources. Conservez les fichiers de licence. Toute personne recevant le jeu peut lire les scripts Lua.

L’export de l’APK d’un jeu et du paquet AAB demande toujours un ordinateur. L’éditeur Android doit être une version contenant le lecteur Web et cette commande. La préversion 90 ne les inclut pas ensemble.

Sur ordinateur, **Exporter le jeu → Web 2D (HTML et Lua)** permet aussi de produire un dossier. Pour automatiser le même parcours, choisissez un dossier vide ou une nouvelle archive.

```sh
agr_editor --create-project Duel --template cards --name Duel
agr_editor --project Duel --export web --output MonSite
agr_editor --project Duel --export web-zip --output Duel.zip
```

### Fonctions disponibles dans le navigateur

- Rendu 2D par Canvas, caméra orthographique, hiérarchie, sprites teintés et découpés dans une feuille, parallaxe et particules CPU simples émises depuis un point. Les cartes de tuiles acceptent les tableaux et les suites compressées du moteur. Seules les cellules dans le champ de la caméra sont dessinées.
- Les scripts peuvent modifier le terrain pendant le jeu avec `map:tile(x,y)`, `map:setTile(x,y,frame)`, `map:setTiles(grille,correspondances)` et `map:tilemapSize()`. La case (1, 1) se trouve en bas à gauche. Les images commencent à zéro, et -1 efface une case. Chaque clone possède sa propre copie des cellules. Pour conserver le terrain après la fermeture, sauvegardez votre grille avec `agr.save` puis réappliquez-la au démarrage.
- Création d’entités par `agr.clone`, renommage, destruction, lecture de la position dans le monde, apparitions de particules, secousses et flashs. Un nouvel exemplaire lance son script à l’image suivante.
- Interface avec canevas, rectangles ancrés, images, texte, polices, boutons et messages Lua. Le pointeur principal fonctionne à la souris ou au toucher. Le clavier conserve les touches et les axes horizontaux et verticaux.
- Traductions du projet lues depuis `assets/localization.csv`, remplacement des arguments, langue du navigateur et changement par `agr.locale.set`.
- Clips audio 2D, volume, hauteur, boucles et réglages de bus. Les sons automatiques attendent la première interaction. Utilisez des formats pris en charge par le navigateur.
- `agr.save` pour les données JSON, y compris les booléens, tableaux denses et tables à clés texte. Les fichiers texte `user://` et les sauvegardes sont stockés dans `localStorage` par origine, chemin de page et nom de jeu. Un déplacement du site ou la suppression des données du navigateur peut rendre ces données indisponibles. Si le stockage est bloqué ou saturé, les changements restent en mémoire et `flush()` renvoie faux. Servez le jeu depuis une adresse stable pour tester la persistance.
- Modules Lua par `require("assets://games/scripts/common.lua")`. Les URI des ressources référencées dans le code doivent apparaître sous forme de chaînes littérales. Une séquence d’images numérotées comme `"assets://images/stage_" .. n .. ".png"` est incluse si la première image porte le numéro 0 ou 1. Vérifiez le contenu du ZIP avant diffusion.

### Passer du menu à un niveau

Créez deux scènes 2D avec une caméra orthographique principale dans chacune. Enregistrez-les dans `scenes`. Depuis un script du menu, demandez la scène suivante à la fin de l’image.

```lua
function Menu:jouer()
    agr.loadScene("game://scenes/niveau1.agrscene")
end
```

Pour revenir, appelez `agr.loadScene("game://scenes/main.agrscene")` en adaptant le nom de la scène de départ. Sur ordinateur, Échap revient aussi à la scène de départ. Les scripts qui ont démarré reçoivent `onDestroy` avant la bascule. Les entités, les effets et l’interface sont recréés à chaque visite. Les sauvegardes, la langue et les réglages des bus audio restent partagés entre les scènes d’un même jeu. Utilisez des clés de sauvegarde distinctes pour chaque mini-jeu.

Indiquez les URI complètes entre guillemets dans les scripts ou dans les propriétés texte des composants Script. La propriété `scenes` du lanceur accepte plusieurs URI séparées par un point-virgule. Les chemins construits à la volée doivent aussi être déclarés sous cette forme. L’exporteur suit ces liens et vérifie chaque scène une seule fois. Une scène manquante ou incompatible bloque la création de l’archive. Une URI absente du paquet provoque une erreur Lua sans quitter la scène courante. Le navigateur précharge les ressources de toutes ces scènes. Limitez leur poids sur mobile.

Le lecteur fournit un sous-ensemble des API natives. La physique, le chargement asynchrone de scènes, la 3D, les tuiles automatiques ou animées, le multijoueur natif, les shaders personnalisés, les effets de mixage avancés et les plugins natifs exigent encore le lecteur de bureau ou Android. Les fonctions Lua non prises en charge peuvent échouer au lancement. Les images à neuf tranches, les transformations de rectangles complexes et la typographie avancée peuvent différer.

### Vérification des modèles et de la sauvegarde

Depuis le dépôt, avec Node, `playwright-core`, `AGR_CHROMIUM` pointant vers un exécutable Chromium et le lecteur Linux à côté de l’éditeur, lancez la commande suivante. Ajoutez `--godot godot` pour comparer le scénario de sauvegarde avec Godot 4 installé sur la machine.

```sh
python3 tests/web_games.py build/debug/bin/agr_editor
```

Le test ouvre les archives décompressées, joue une carte, termine les tours, relance la partie, achète un mineur, sème et arrose, ouvre une boutique et construit une tour avant une vague. Il vérifie la persistance après rechargement. Le contrôle complémentaire Godot compare la reprise d’un compteur et d’un inventaire, sans mesurer la vitesse de rendu.

## Activer le rendu indirect et les ombres dans le brouillard

Dans le composant **PostProcess**, utilisez un [profil avec atmosphère](3D.md). Ces effets sont désactivés à la création.

- Activez `screenSpaceGI`. Réglez la distance en unités de la scène avec `giRadius` et la contribution indirecte avec `giIntensity`. Un mur coloré proche éclaire les surfaces voisines.
- Activez `heightFog` et `volumetricShadows`. Ajoutez un soleil directionnel et donnez à `fogDensity` et `fogSunScatter` une valeur positive. Un obstacle visible réduit la diffusion du soleil dans le brouillard situé derrière lui.

Les deux effets exploitent la profondeur de la caméra. Une occlusion hors champ peut disparaître. Le brouillard ne calcule pas les ombres des lumières locales. Mesurez le coût sur l’appareil cible.

## Précalculer une texture d’éclairage

Préparez un maillage statique unique. Dépliez sa première couche UV dans le carré unité avec des îlots séparés. Réunissez les obstacles et les surfaces réceptrices dans le même maillage. Enregistrez le PNG dans le dossier des ressources du projet.

```sh
agr_editor --bake-lightmap niveau.obj --output MonJeu/assets/lightmap.png --resolution 256 --sun 0.5,1,0.3
```

La direction pointe vers le soleil dans le repère du modèle. La résolution va de 8 à 2048 pixels par côté. Le calcul CPU combine une lumière diffuse directionnelle, les ombres portées et un terme ambiant constant. Il teste les triangles pour chaque texel couvert. Commencez à basse résolution sur les grands maillages. Le calcul ignore les autres objets de la scène et les rebonds indirects.

Copiez [lightmap.agrshader](../examples/lightmap.agrshader) dans `assets` et sélectionnez-le sur le [matériau](SHADERS.md) du maillage. Le shader applique la texture à la couleur de base. Si vous changez le nom du PNG, modifiez `lightAtlas`. Recalculez la texture après tout changement de géométrie ou de direction du soleil. Utilisez un nouveau nom de fichier pour conserver la version précédente.

## Synchroniser une cinématique

1. Dans **Animation**, ouvrez **Cinématique · montage audio et animation**. Donnez un nom au montage ou chargez une séquence existante.
2. Ajoutez une piste **Position**. Entrez le nom unique de l’entité, un départ à 0 seconde et une durée de 2 secondes. Réglez les coordonnées locales de départ et d’arrivée.
3. Ajoutez une piste **Audio** à 0,5 seconde. Choisissez un fichier existant, par exemple `assets://audio/click.wav`. La durée limite la lecture du son. Une piste **État Animator** déclenche une transition au moment indiqué et laisse ensuite la machine à états prendre la suite.
4. Cliquez sur **Enregistrer**. Le montage est écrit dans `assets/cinematics` et le lecteur dans `assets/scripts/agr_sequence.lua`. Le panneau protège les fichiers existants.
5. Attachez ce script à une entité active et réglez la propriété `sequence` sur `assets://cinematics/intro.json` ou le nom choisi. Enregistrez et lancez la scène.

Le lecteur utilise l’horloge du jeu et interpole linéairement les positions. Le démarrage des sons se fait à la précision d’une image. Les sons dont toute la fenêtre est déjà passée sont ignorés. Évitez les pistes de mouvement simultanées qui écrivent sur la même entité.

## Déboguer et mesurer à distance

Le lecteur ouvre le port TCP 47683 sur la boucle locale uniquement sur demande. Utilisez un code aléatoire différent à chaque session. Sur ordinateur, lancez le lecteur avec un jeu exporté.

```sh
code=$(python3 -c 'import secrets; print(secrets.token_hex(16))')
echo "$code"
agr_player --game MonExport/MonJeu/game --inspect "$code"
```

Dans **Profileur → Appareil distant (USB / localhost)**, collez le code et connectez-vous. Les temps CPU, les moyennes, les pics et les appels sont remontés quatre fois par seconde. Entrez un URI de script et une ligne, puis posez un point d’arrêt. Vous pouvez inspecter la pile et les variables locales, avancer d’une instruction ou reprendre. Le jeu reprend également à la perte de la connexion. L’interface ne propose ni exécution de code à distance ni modification des variables.

Pour Android, reconstruisez le [modèle du lecteur](EXPORT.md), activez l’accès réseau, exportez et installez un **APK de débogage**. Connectez un appareil de confiance avec le débogage USB autorisé. Le script suivant vérifie `run-as`, réserve le port, redémarre le jeu et affiche le code de session. Remplacez l’identifiant par celui du paquet. Ajoutez `--serial NUMERO` si nécessaire.

```sh
python3 tools/inspect_android.py com.exemple.monjeu
```

L’activité lit une fois le code dans les fichiers privés d’une application débogable. Une version de diffusion ignore le fichier. Après la session, déconnectez le profileur, fermez le jeu et retirez le transfert de port.

```sh
python3 tools/inspect_android.py com.exemple.monjeu --stop
```

## Associer deux joueurs

Démarrez le service HTTP de mise en relation avec Python 3.

```sh
python3 tools/matchmaker.py
```

Copiez [agr_matchmaker.lua](../examples/agr_matchmaker.lua) dans `assets/scripts`. Attachez ce composant à une entité active sur chaque client. Ouvrez deux instances avec la même valeur de `queue` (par défaut `duel`). Les premiers inscrits sont servis en premier. Le premier joueur héberge la partie avec un mot de passe temporaire. Le deuxième rejoint le port UDP annoncé. Le jeu récupère la session avec [agr.net](NETWORK.md). Il reste responsable de sa fermeture.

Le service écoute par défaut sur `127.0.0.1:8085`. Sur un réseau local de confiance, passez `--bind` suivi de l’adresse privée du serveur et réglez `url` dans les deux jeux. Autorisez leur communication UDP directe. Les tickets sont en mémoire et expirent après 10 secondes sans interrogation ou 20 secondes après l’association. Le client abandonne la recherche après 90 secondes. Le service utilise HTTP en clair et ne fournit ni relais, ni traversée NAT, ni hébergement public. Ne l’exposez pas directement à Internet.

## Vérifications reproductibles

Avec un affichage OpenGL, le port local 47683 libre et Pillow installé, exécutez les tests depuis la racine du dépôt.

```sh
python3 tests/production.py build/check/bin/agr_editor build/check/bin/agr_player
lua tests/sequence.lua
ctest --test-dir build/check --output-on-failure
```

Le test Python crée des projets temporaires, lit les pixels du PNG, contrôle les refus d’export, inspecte un jeu exporté, associe deux lecteurs et lance une cinématique. Le test Lua vérifie les dates des événements sur une horloge déterministe. Une vérification USB sur un téléphone réel reste nécessaire.

Pour le test facultatif dans Chromium, installez Node.js avec `playwright-core` et faites pointer la variable `AGR_CHROMIUM` sur le binaire du navigateur. Ajoutez `--browser` à la commande Python pour contrôler le dessin du sprite et les entrées clavier et tactiles.
