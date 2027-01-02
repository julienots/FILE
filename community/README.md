# Communauté AGR Engine

[Télécharger le pack communauté](https://github.com/julienots/FILE/raw/refs/heads/claude/agr-engine-performance-1y75ff/release/AGR-Communaute.zip) · [Kit Linux pour créer des jeux](https://raw.githubusercontent.com/julienots/FILE/843e9edb0caa01c3624aba3c6d8141150eb9bd5a/release/AGR-Linux-x86_64.tar.gz) · [Guide pour les assistants](ASSISTANTS.md)

Décompressez le pack et ouvrez **index.html**. Vous y trouverez un catalogue consultable hors ligne, 28 paquets, leurs sources, un exemple jouable et des liens pour échanger sur GitHub. AGR est un moteur propriétaire de Superessence Studio.

## Jouer et modifier

Ouvrez **Eclats.html** dans un navigateur. Touchez les cristaux pendant vingt secondes. Une erreur ou une attente de 1,2 seconde remet le multiplicateur à un. Une même adresse Web permet de retrouver son record si le navigateur autorise le stockage local.

Pour modifier le jeu, ouvrez **Eclats/project.agrproject** dans AGR. Essayez de remplacer `20` par `30` dans l'appel `Challenge.new` du [script de jeu](eclats.lua) et adaptez la consigne. Les quatre nouveaux modules sont déjà installés dans le projet.

| Paquet | Utilisation |
| --- | --- |
| [tap-challenge](../packages/tap-challenge) | Lance une manche et choisit une nouvelle case après chaque réussite. |
| [countdown](../packages/countdown) | Gère la durée, la pause et la fin de partie. |
| [combo-score](../packages/combo-score) | Compte les séries et limite le multiplicateur. |
| [local-scores](../packages/local-scores) | Conserve un classement local avec `agr.save`. |

## Utiliser un paquet dans un autre projet

Dans l'éditeur Web 3, ouvrez **Affichage → Plugins et paquets → En ligne**, collez l'adresse complète ci-dessous, choisissez **Charger l'index**, puis **Installer** sur `tap-challenge`. Les trois dépendances sont incluses. Le raccourci de bibliothèque intégré aux anciens binaires peut encore afficher le catalogue précédent.

```text
https://raw.githubusercontent.com/julienots/FILE/d5e8d68154ffad3beebcf28e4146eafff515808b/editor/resources/packages/index.json
```

Sans réseau, utilisez le dossier **catalogue** du ZIP comme dépôt local. Le kit Linux permet aussi `./agr install MonJeu tap-challenge`. Les modules Lua s'importent dans un script de jeu avec `require("assets://kits/tap-challenge/main.lua")`. Certains autres paquets sollicitent des fonctions natives. Consultez le [périmètre du lecteur Web](../docs/PRODUCTION.md) avant l'export.

## Créer avec un assistant

Copiez cette consigne et adaptez la demande de jeu.

> Lis https://raw.githubusercontent.com/julienots/FILE/refs/heads/claude/agr-engine-performance-1y75ff/community/ASSISTANTS.md et utilise AGR dans ton propre environnement pour créer un jeu 2D original de collecte avec trois niveaux, des commandes tactiles et un bouton Rejouer. Teste le résultat et donne-moi le HTML jouable, le projet ZIP et une capture. Précise ce que tu as pu vérifier.

Cela demande un assistant autorisé à télécharger et exécuter des programmes sous Linux. Il peut aussi recevoir [l'archive](https://raw.githubusercontent.com/julienots/FILE/843e9edb0caa01c3624aba3c6d8141150eb9bd5a/release/AGR-Linux-x86_64.tar.gz) en pièce jointe. Rien à lancer sur le téléphone pendant la création.

## Participer sur GitHub

[Voir les échanges AGR](https://github.com/julienots/FILE/issues?q=is%3Aissue%20AGR%20in%3Atitle). Les liens ci-dessous ouvrent des brouillons publics à compléter avant envoi. Un compte GitHub est nécessaire pour publier.

- [Demander de l’aide](https://github.com/julienots/FILE/issues/new?title=%5BAGR%5D%20Aide%20%E2%80%94%20&body=Mon%20objectif%0A%0AVersion%20d%E2%80%99AGR%20et%20syst%C3%A8me%0A%0ACe%20que%20j%E2%80%99ai%20essay%C3%A9%0A%0AO%C3%B9%20je%20bloque)
- [Signaler un bug](https://github.com/julienots/FILE/issues/new?title=%5BAGR%5D%20Bug%20%E2%80%94%20&body=Version%20d%E2%80%99AGR%20et%20syst%C3%A8me%0A%0A%C3%89tapes%20minimales%0A1.%20%0A2.%20%0A%0AR%C3%A9sultat%20attendu%0A%0AR%C3%A9sultat%20obtenu%0A%0ALogs%20sans%20donn%C3%A9es%20personnelles%20et%20lien%20vers%20une%20reproduction%20minimale)
- [Proposer un kit](https://github.com/julienots/FILE/issues/new?title=%5BAGR%5D%20Kit%20%E2%80%94%20&body=Nom%20et%20utilit%C3%A9%0A%0ASources%2C%20auteur%20et%20droits%20de%20diffusion%0A%0AD%C3%A9pendances%0A%0AExemple%20d%E2%80%99utilisation%20et%20tests)
- [Présenter un jeu](https://github.com/julienots/FILE/issues/new?title=%5BAGR%5D%20Jeu%20%E2%80%94%20&body=Titre%20et%20description%0A%0AVersion%20d%E2%80%99AGR%20et%20appareils%20test%C3%A9s%0A%0ACommandes%0A%0ACapture%20ou%20lien%20public%20et%20cr%C3%A9dits%0A%0AAvis%20recherch%C3%A9s)

Lisez le [guide de contribution](../CONTRIBUTING.md) pour créer un paquet ou proposer une modification. Partagez seulement les ressources que vous avez le droit de diffuser. Évitez les clés de signature, journaux privés et données personnelles. Décrivez le problème et respectez les personnes.
