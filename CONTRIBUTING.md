# Contribuer à AGR Engine

Cherchez d'abord un [sujet AGR](https://github.com/julienots/FILE/issues?q=is%3Aissue%20AGR%20in%3Atitle) semblable. Le [point d'entrée communautaire](community/README.md) propose des modèles pour une question, un bug, un jeu ou un nouveau paquet. Pour un problème, joignez un petit exemple reproductible. Évitez les secrets et les informations personnelles. Discutez du code avec respect.

## Proposer une modification

Partez de la branche **claude/agr-engine-performance-1y75ff** et sélectionnez-la comme destination de la pull request. La branche par défaut du dépôt contient un autre projet. Décrivez le changement, les plateformes vérifiées et les limites observées. Indiquez la provenance et les droits des ressources fournies. Le moteur reste propriétaire.

## Créer un paquet

Depuis la racine du dépôt, avec Python 3, choisissez un nom libre et créez un exemple.

```sh
python3 tools/agr_package.py init dash-2d --author "Votre pseudo" --description "Esquive au sol"
python3 tools/agr_package.py check
```

Modifiez `packages/dash-2d/assets/kits/dash-2d/main.lua` et le README généré. Renseignez la version, les dépendances directes et la description dans `package.json`. Indiquez les fonctions natives nécessaires, les conditions d'utilisation et un exemple de test. Pour une correction d'un paquet existant, augmentez sa version.

Construisez un catalogue dans un **nouveau dossier**. Adaptez le chemin de l'éditeur à votre compilation ou au [kit Linux](https://raw.githubusercontent.com/julienots/FILE/843e9edb0caa01c3624aba3c6d8141150eb9bd5a/release/AGR-Linux-x86_64.tar.gz).

```sh
python3 tools/agr_package.py build build/catalogue-test --editor ./build/debug/bin/agr_editor --title "Paquets officiels AGR ENGINE"
python3 tools/agr_package.py check --index build/catalogue-test
```

Dans un projet vierge, utilisez le catalogue de test comme dépôt et vérifiez l'installation, le comportement et la désinstallation. Pour une intégration dans le dépôt, synchronisez les archives modifiées et `index.json` dans `editor/resources/packages`, retirez les anciennes versions remplacées et contrôlez l'ensemble. Si vous avez uniquement les sources, utilisez le lien **Proposer un kit** pour les soumettre.

```sh
python3 tools/agr_package.py check --index editor/resources/packages
lua5.4 tests/community_kits.lua
AGR_EDITOR=build/debug/bin/agr_editor python3 tests/test_community.py
AGR_BIN=build/debug/bin python3 tests/test_agr_project.py
```

Ajoutez des tests pour votre contribution. Avec Mesa et le lecteur de bureau, `AGR_PREVIEW=1` active aussi le test de capture. Pour tester la commande du dépôt, utilisez `AGR_BIN=build/debug/bin ./agr --help` puis gardez la variable `AGR_BIN` pour toutes les commandes du projet.

Après publication des paquets, fixez leur révision dans le guide et dans l'outil de distribution. Depuis la racine du dépôt, `python3 tools/agr_community.py chemin/vers/AGR sortie.zip` génère le pack à partir du kit Linux extrait et des sources actuelles. La génération n'envoie rien sur GitHub.
