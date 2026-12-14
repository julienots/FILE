# Cahier des charges : mécaniques avancées

Demande : « rajoute des nouvelles mécaniques poussées », sur les trois fronts : gameplay, outils
de l'IA (MCP), animation et physique, ce dernier **à fond**. Référence de qualité : ce que font
les moteurs et les jeux du marché (traversée à la Titanfall / Mirror's Edge, ragdoll actif à la
Euphoria / GTA, destruction à la Battlefield, combat à combos des jeux d'action), à l'échelle d'un
moteur mobile.

Règles communes à chaque mécanique :

- **Composant réfléchi** (inspecteur, sauvegarde de scène, prefabs, annulation) et réglages
  par défaut qui donnent un bon résultat sans toucher à rien.
- **API Lua** documentée (`lua_api`) et **outil MCP** pour que l'IA s'en serve.
- **Déterministe et testé** : logique pure testée sans moteur, puis intégration testée avec Jolt.
- **Mobile d'abord** : pas d'allocation par image dans les chemins chauds, coût mesuré.
- **Lisible en jeu** : état exposé (pour le debug, l'animation et les scripts).

## Lot A : animation et physique (prioritaire, à fond)

| # | Mécanique | Contenu | Critère d'acceptation |
|---|---|---|---|
| A1 | **Traversée 3D** (`Traversal3D`, sur le contrôleur de personnage) | dash (sol et air, nombre de dashes en l'air, recharge, fenêtre d'invulnérabilité), course sur les murs (détection latérale, gravité réduite, durée max, saut mural), accroche aux rebords (détection avant + haut, suspension, déplacement latéral, hissage), nage (dans `WaterVolume3D` : flottaison, surface, plongée, sortie), grappin (visée, corde à longueur fixe qui balance en pendule, enroulement), saut à hauteur variable, coyote time, mémoire du saut | chaque état atteint, quitté et enchaîné dans un test Jolt ; état courant lisible (`state`) pour l'animation |
| A2 | **Ragdoll généré et actif** | ragdoll construit depuis le squelette (capsules à la taille des os, articulations *swing-twist* aux limites anatomiques, masses par segment) ; mode **actif** : les articulations suivent la pose animée avec une force réglable ; **réaction aux coups** (impulsion sur un os, perte d'équilibre partielle, retour à l'animation) ; mort (ragdoll complet) et **relevé** (retour à l'animation en fondu) | un personnage tombe, se relève ; un coup fait plier la partie touchée puis il récupère ; tests de construction et de stabilité |
| A3 | **Destruction** | fracture de Voronoï d'un maillage en morceaux convexes (précalculée, déterministe), `Destructible3D` qui casse au-delà d'un seuil d'impact ou par script, débris physiques à collision convexe, éclats au point d'impact, débris qui disparaissent (budget mobile) | volume conservé à 1 % près ; casse au bon seuil ; nombre de débris borné |

## Lot B : gameplay

| # | Mécanique | Contenu | Critère d'acceptation |
|---|---|---|---|
| B1 | **Combat** | hitbox / hurtbox, attaques avec fenêtres actives, combos (tampon d'entrée, fenêtres d'enchaînement), dégâts, recul, gel de l'image au coup (*hitstop*), invulnérabilité (liée au dash) | un combo à 3 coups s'enchaîne seulement dans la fenêtre ; un coup ne touche qu'une fois par attaque |
| B2 | **Inventaire** | base d'objets (JSON), piles, emplacements, équipement, poids, sauvegarde | ajout / retrait / pile / équipement testés ; sauvegarde relue à l'identique |
| B3 | **Dialogues et quêtes** | graphe de dialogue à choix, conditions et effets sur des variables, quêtes à objectifs, événements, sauvegarde | un dialogue à branche et une quête complète testés ; sauvegarde relue |

## Lot C : outils de l'IA (MCP)

| # | Outil | Contenu |
|---|---|---|
| C1 | Clic et glisser à une position de la vue de jeu | souris simulée sur la vue jeu |
| C2 | Variables des scripts en jeu | lire et écrire les champs `self` d'un script pendant la partie |
| C3 | Outils des nouvelles mécaniques | traversée, ragdoll, destruction, combat, inventaire, dialogues, quêtes |

## État (14 décembre 2026)

Les trois lots sont livrés et vérifiés (suite complète et smoke test de l'éditeur à chaque lot).
Restent hors de ce cahier : parade et hitbox qui suit l'arme, ragdoll des quadrupèdes, plusieurs
inventaires par partie. Détails d'utilisation : [MECANIQUES.md](MECANIQUES.md).

## Ordre de livraison

A1, A3, A2, puis B1, B2, B3, puis C ; un commit vérifié par lot (tests unitaires, suite complète,
smoke test). Les modules de logique pure (fracture, inventaire / dialogues / quêtes) peuvent être
écrits en parallèle par des agents, dans des fichiers neufs, puis intégrés et revus.

## Hors périmètre

Destruction en temps réel non précalculée, simulation de tissus sur les personnages, IA ennemie
(navigation déjà en place), réseau des nouvelles mécaniques.
