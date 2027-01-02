# Créer et tester un jeu avec AGR Engine

Ce dossier Linux contient le véritable éditeur AGR Web 3 et le lecteur natif compilés depuis la révision `5f6329c`, les outils Python et les 28 paquets du catalogue `d5e8d68`. Les commandes ci-dessous s'exécutent depuis le dossier contenant `agr`, dans un espace de travail privé et accessible en écriture. Aucun compte, clé d'API ou téléphone requis. Aucune installation globale.

## Vérifier l'environnement

Linux x86-64, Python 3.9 ou plus récent, glibc 2.38 ou supérieure et libstdc++ fournissant GLIBCXX_3.4.32. Pour la capture native, il faut aussi OpenGL et EGL Mesa avec rendu logiciel (sur Ubuntu 24.04, paquets `libgl1 libegl1 libegl-mesa0 libgl1-mesa-dri`). Les exports Web fonctionnent sans affichage. Si l'environnement bloque l'exécution native, indiquer ce qui a réellement été fait.

```sh
uname -sm
getconf GNU_LIBC_VERSION
python3 --version
./agr --help
```

## Faire un jeu

1. Définir les commandes, la condition de victoire ou de défaite et le redémarrage. Pour rendre un HTML, utiliser le sous-ensemble décrit dans `editor_resources/docs/PRODUCTION.md`. Il comprend l'interface, le Lua, les sprites, les tuiles et les scènes 2D. La physique native, le réseau natif et la 3D demandent le lecteur natif.
2. Choisir une base dans un **nouveau dossier**. `./agr new MonJeu` donne une caméra et un logo. `./agr new Duel --template cards` fournit un exemple complet. `cp -R examples/Eclats MonJeu` fournit un jeu tactile minimal et ses quatre kits. Les exemples sont des points de départ. Adapter la boucle de jeu, les graphismes et les règles au brief.
3. Lire `project.agrproject` et la scène JSON désignée par `startupScene`. Utiliser `./agr info MonJeu`. Pour déplacer le logo du projet vide, `./agr set MonJeu 'AGR Mark' Transform position '[2,0,0]'`. La commande remplace un champ existant, vérifie le type et écrit la scène sur place. Travailler sur une copie. Pour de nouvelles entités, modifier le JSON avec des identifiants hexadécimaux uniques de 16 caractères et des parents valides. Choisir un nom de projet et un packageId distincts.
4. Écrire la logique dans `assets/scripts` et référencer son URI dans `components.Script.script`. Comparer `examples/Eclats/scenes/main.agrscene` et `examples/Eclats/assets/scripts/eclats.lua`. Utiliser les guides `editor_resources/docs/SCRIPTING.md` et `API.md`. Pour le Web, vérifier chaque API dans `PRODUCTION.md`. Garder les URI littérales pour que l'exporteur détecte les ressources.
5. Le catalogue local `editor_resources/packages/index.json` décrit les modules et leurs dépendances. Dans un projet sans ces modules, `./agr install MonJeu tap-challenge` installe aussi `countdown`, `combo-score` et `local-scores`. Ouvrir les sources sous `assets/kits` pour apprendre leur API.

```lua
local Challenge = require("assets://kits/tap-challenge/main.lua")
local Jeu = {}
function Jeu:onStart()
    self.partie = Challenge.new("score.v1", 20)
    self.partie:start()
end
function Jeu:onUpdate(dt)
    if self.partie:tick(dt) then
        print(self.partie.combo.points)
    end
end
return Jeu
```

## Vérifier puis livrer

```sh
./agr preview MonJeu rendu.png --frame 30
./agr web MonJeu jeu.html
python3 -m zipfile -c projet.zip MonJeu
```

- `preview` exporte une copie temporaire, exécute les scripts avec le vrai lecteur en rendu logiciel, ignore l'écran de démarrage et isole les sauvegardes. Exécuter uniquement du contenu de confiance. Lire les journaux et examiner la capture. Une capture ne vérifie pas les commandes.
- Ouvrir le HTML dans un navigateur si disponible. Tester une partie, la reprise, les formats portrait et paysage et l'absence d'erreurs. Utiliser une même origine et un même chemin pour tester les sauvegardes. Répéter avec des noms de sortie différents après correction. Les commandes refusent d'écraser les fichiers.
- Avant d'archiver, retirer du dossier à livrer les secrets, clés, caches et sauvegardes personnelles. Conserver les licences. Rendre au demandeur le jeu HTML, le ZIP du projet modifiable et la capture PNG si obtenue, en précisant les vérifications effectuées et les limites rencontrées. Le SDK Android et les modèles APK ne sont pas inclus.
