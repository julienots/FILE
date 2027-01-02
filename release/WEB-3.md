# AGR Engine Editor Web 3

Cette préversion d’AGR Engine permet de relier un menu et plusieurs niveaux dans un seul jeu Web 2D. Le lecteur Web appelle les méthodes de sortie Lua au changement de scène, réinitialise le décor et conserve les données enregistrées. Les jeux se téléchargent avec le projet modifiable.

## Télécharger

- [Éditeur Android ARM64, Android 8 ou plus](./AGR-ENGINE-Editor-Web3.apk?raw=1)
- [AGR Arcade, six jeux et sept scènes modifiables](./AGR-Arcade-Web3.zip?raw=1)
- [Code du moteur utilisé pour ces fichiers](https://github.com/julienots/FILE/commit/5f6329cd4928eaa133007a1929f449fe9cf57fa1)
- [Compilation de l’APK sur GitHub Actions](https://github.com/julienots/FILE/actions/runs/53335425732)
- [Guide d’export Web](../docs/PRODUCTION.md)

L’application s’appelle **AGR ENGINE Editor Web 3**. Son identifiant est com.superessence.agrengine.editor.previewweb3. Elle utilise une clé de test et peut cohabiter avec les préversions 90 et Web 2. Les données privées restent dans chaque application. Conservez une copie des projets importants dans un dossier accessible avant de changer de version.

La signature, l’alignement des bibliothèques et les ressources de l’éditeur ont été contrôlés. L’installation et le rendu sur un appareil Android restent à vérifier. Les outils Android sur ordinateur sont nécessaires pour publier votre propre jeu en APK ou AAB.

## Essayer les scènes

1. Décompressez l’archive AGR Arcade. Ouvrez **Arcade.html** dans un navigateur moderne. Le menu utilise les mêmes commandes que les scènes du projet.
2. Choisissez un jeu en touchant sa vignette ou avec les touches 1 à 6. Essayez **Marée basse** pour jouer aux cinq îles. Le bouton **Menu** ou la touche Échap ramène à la sélection. Pour profiter des cinq autres jeux sur téléphone, privilégiez le format paysage.
3. Pour modifier le jeu, ouvrez **Arcade/project.agrproject** dans cette version d’AGR. Le composant Script de l’entité Menu contient les liens vers les six scènes jouables. Le script retour.lua demande le retour à l’accueil.
4. Enregistrez puis choisissez **Fichier → Exporter Web 2D (.zip)**. Décompressez la nouvelle archive dans un autre dossier et ouvrez **web/index.html**.

Le lecteur accepte les appels à agr.loadScene avec des chemins explicites comme game://scenes/maree.agrscene. Les ressources des scènes liées sont préchargées. La physique, les transports réseau natifs, le chargement asynchrone de scènes et la 3D requièrent le lecteur natif. Le stockage des parties dépend de l’adresse de la page et du navigateur.

## Empreintes SHA-256

~~~text
3c53c7ef2afb39ca329f7d526ace63a507e03b8953921d9dc831608aaf23760e  AGR-ENGINE-Editor-Web3.apk
a985717c4f50ff3781ac9b48998f8fd0ce729f6daa892830aa0c5c207560d096  AGR-Arcade-Web3.zip
~~~
