# AGR Engine Editor Web 2

Cette préversion permet de créer un projet 2D et de l’exporter pour le navigateur depuis Android ou depuis un ordinateur. L’éditeur ARM64 et les six jeux ont été produits avec la révision [d5dc192](https://github.com/julienots/FILE/commit/d5dc192e0f35c2b5b2d6b64004695ebc9df7c532).

- [Télécharger l’éditeur Android ARM64](./AGR-ENGINE-Editor-Web.apk?raw=1) · Android 8 ou plus · [Compilation GitHub Actions](https://github.com/julienots/FILE/actions/runs/53296585072)
- [Télécharger les six jeux Web et le projet Marée basse](./AGR-6-jeux-Web.zip?raw=1) · Décompresser puis ouvrir index.html
- [Consulter le guide de production](../docs/PRODUCTION.md)

L’application porte le nom **AGR ENGINE Editor Web**. Elle utilise une clé de test et l’identifiant com.superessence.agrengine.editor.previewweb. Elle s’installe séparément de la préversion 90. Les projets privés de cette dernière restent dans son espace de stockage. Avant de changer de version, garder une copie des projets importants dans un dossier accessible. Deux APK de préversion générés par des compilations séparées peuvent avoir des clés incompatibles.

## Essayer l’export

1. Créer un projet de cartes, de cristaux, de ferme, de boutiques ou de défense de tours.
2. Enregistrer les scènes et scripts. En mode édition, choisir **Fichier → Exporter Web 2D (.zip)**.
3. Décompresser le paquet et ouvrir web/index.html. Utiliser une adresse de site stable pour conserver les sauvegardes dans le navigateur.

Le dossier MareeBasse de la collection contient un projet modifiable. Il illustre la modification des tuiles en Lua, l’annulation de coups et la reprise d’une partie au dernier niveau débloqué. La collection contient aussi un script Python facultatif pour distribuer un jeu sous forme d’un fichier HTML autonome.

La physique, la 3D, le réseau natif et les transitions de scène restent hors du lecteur Web. L’export des jeux Android en APK et AAB demande toujours un ordinateur avec les outils Android. Le contrôle automatisé de l’APK porte sur son contenu, sa signature et son alignement. Il reste à essayer l’interface et le sélecteur de fichiers sur un téléphone.

## Empreintes SHA-256

    4e307dec67ddc2da8a6609bbcf845ffd443415f26f57595ea6d275a8862d89a2  AGR-ENGINE-Editor-Web.apk
    460a64223d6db8ee6c621247ad91a10ec1f5d1001ace1142cde13b1df3fcd673  AGR-6-jeux-Web.zip
