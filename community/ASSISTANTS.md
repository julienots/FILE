# Créer un jeu AGR dans l'environnement de l'assistant

L'utilisateur choisit le jeu. Travailler dans un dossier vide du terminal de l'assistant. Le téléphone du joueur reste hors du processus de création. Le téléchargement public est facultatif si l'utilisateur a fourni l'archive correspondante. Aucun identifiant GitHub ou service d'IA particulier n'est requis.

## Installer le kit localement

Prévoir un environnement Linux x86-64 autorisant les exécutables natifs, Python 3.9+, glibc 2.38+ et libstdc++ avec GLIBCXX_3.4.32 (par exemple Ubuntu 24.04). L'aperçu natif utilise OpenGL et EGL Mesa en rendu logiciel. L'export HTML ne dépend pas d'un écran. Prévoir environ 300 Mo libres pour un petit projet et les exports temporaires.

Dans un répertoire vide, utiliser ce bloc de commandes. Si l'archive a été jointe, omettre la ligne curl. Interrompre en cas d'erreur, notamment si l'empreinte diffère.

```sh
set -e
curl -fL --retry 2 -sS 'https://raw.githubusercontent.com/julienots/FILE/843e9edb0caa01c3624aba3c6d8141150eb9bd5a/release/AGR-Linux-x86_64.tar.gz' -o AGR-Linux-x86_64.tar.gz
printf '%s  %s\n' 'f70100ee29fcc9cadfc5dfd201a57de9ca10bb0eb778a677e2b9f0fa33887de7' 'AGR-Linux-x86_64.tar.gz' | sha256sum -c -
tar -xzf AGR-Linux-x86_64.tar.gz
cd AGR
./agr --help
cat CLAUDE.md
```

Le téléchargement est fixé à une révision précise. Ne pas utiliser sudo. Respecter les restrictions de l'environnement. Si le téléchargement est interdit, le fichier `AGR-Linux-x86_64.tar.gz` peut être joint directement dans un environnement qui accepte les fichiers et l'exécution native.

## Produire le jeu demandé

Suivre le guide local `AGR/CLAUDE.md`. Depuis le répertoire `AGR`, créer un projet dans un nouveau dossier, développer les scènes et scripts Lua puis tester et exporter. Pour un point de départ jouable, copier `examples/Eclats` ou utiliser un modèle comme `cards`. Voici un exemple de commandes pour un projet vierge.

```sh
./agr new MonJeu
./agr info MonJeu
./agr install MonJeu tap-challenge
# Créer ici le jeu demandé dans MonJeu/scenes et MonJeu/assets.
# Installer un module rend son API disponible. Il faut écrire le jeu qui l'utilise.
./agr preview MonJeu rendu.png
./agr web MonJeu jeu.html
python3 -m zipfile -c projet.zip MonJeu
```

Pour une livraison Web, respecter les limites 2D de `editor_resources/docs/PRODUCTION.md`. Vérifier la capture, jouer une partie dans un navigateur si disponible et corriger les problèmes relevés. Si Mesa est indisponible, essayer l'export HTML et, si possible, une capture dans le navigateur. Préciser la méthode de test, les limites et toute étape restée bloquée.

Rendre le fichier HTML autonome, le projet modifiable en ZIP et une capture PNG si obtenue. Garder les licences et exclure clés, caches et sauvegardes personnelles. Ne rien publier en ligne sans demande de l'utilisateur. La fabrication d'une APK exige une chaîne Android séparée.
