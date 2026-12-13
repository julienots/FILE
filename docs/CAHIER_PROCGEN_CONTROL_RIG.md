# Cahier des charges — génération procédurale et control rig (phase 9.7)

Demande : sur la dernière version d'AGR ENGINE, ajouter à l'éditeur de la génération procédurale et
un control rig très précis qui suit les mouvements, puis comparer chaque élément à Godot en
pourcentage. Base : branche `claude/agr-engine-performance-1y75ff` (7 déc. 2026).

## Règles du projet (rappel, non négociables)

- Pas de faux bouton ni de fonction simulée : chaque bouton fait ce qu'il dit, testé.
- Une génération = une étape d'annulation. Rien n'est détruit hors de la cible choisie.
- Déterministe : même graine, même résultat, sur toutes les plateformes.
- Code et commentaires en anglais, interface et docs en français.
- Tests automatisés + smoke test de l'éditeur avec captures vérifiées à l'œil.
- Ne jamais dire qu'une chose marche sans l'avoir vue marcher ; chiffres de performance mesurés.

## A. Génération procédurale

| # | Exigence | Critère d'acceptation | État |
|---|---|---|---|
| A1 | Aléatoire déterministe | PCG32, même suite pour la même graine, distribution uniforme | ✅ test |
| A2 | Bruits | Perlin 2D / 3D, FBM, ridged, billow, Worley, warp ; bornés, continus | ✅ test |
| A3 | Terrain à préréglages | 6 préréglages distincts, hauteurs dans les bornes, île sous l'eau aux bords | ✅ test + capture |
| A4 | Érosion | hydraulique (ravines) et thermique (talus) ; matière conservée | ✅ test |
| A5 | Peinture automatique | roche sur les pentes, sable en bas, transitions fondues | ✅ test + capture |
| A6 | Donjons | toutes les cases praticables reliées, départ ≠ sortie, murs fermés, boucles réglables | ✅ test |
| A7 | Donjon dans l'éditeur | construit sur GridMap (3D) et Tilemap (2D), marqueurs nommés | ✅ test + capture |
| A8 | WFC | règles apprises d'un exemple, cases imposées, tout voisinage valide | ✅ test |
| A9 | Dispersion | distance minimale garantie, pente / altitude / trous respectés | ✅ test + capture |
| A10 | Panneau éditeur | 4 onglets, onglet suivant la sélection, *Hasard*, glisser un asset, annulation | ✅ smoke test |
| A11 | Lua | `noise`, `noise3`, `fbm`, `ridged`, `cellular`, `poisson` + `dungeon`, `caves`, `wfc` | ✅ test |
| A12 | Performances | mesurées et publiées | ✅ PROCGEN.md |

## B. Control rig selon le mouvement

| # | Exigence | Critère d'acceptation | État |
|---|---|---|---|
| B1 | Pose intacte sur sol plat | aucune dérive après des centaines d'images | ✅ test |
| B2 | Contact lu dans le mouvement | posé si cheville basse et lente ; hystérésis | ✅ test |
| B3 | Verrouillage des pieds | un pied posé ne glisse pas quand le clip dérive ; se libère quand levé | ✅ test |
| B4 | Adaptation au sol | marche montante, trou (bassin abaissé), terrain sans physique, corps Jolt statiques | ✅ test |
| B5 | Pente | semelle alignée à la normale, dans la limite d'angle | ✅ test |
| B6 | Genoux | IK deux os, pôle tiré de la pose, jambe jamais tendue au-delà du clip | ✅ test |
| B7 | Inclinaison | penche dans l'accélération, se redresse à vitesse constante, s'incline dans les virages ; téléportation sans à-coup | ✅ test |
| B8 | Lissage | ressorts critiques indépendants de la cadence | ✅ |
| B9 | Configuration automatique | Mixamo, Rigify, Unreal, noms français ; os d'aide et objets attachés ignorés | ✅ test |
| B10 | Os à ressort | une chaîne suit avec retard et revient au repos | ✅ test |
| B11 | Panneau éditeur | ajout + configuration en un clic, préréglages, os trouvés, état des pieds et courbe en jeu | ✅ smoke test + capture |

## C. Comparaison avec Godot

Un pourcentage par élément, méthode écrite, forces et manques honnêtes, score global :
[COMPARAISON_GODOT.md](COMPARAISON_GODOT.md). ✅

## Hors périmètre (noté pour la suite)

Monde infini par morceaux, graphe de nœuds pour les bruits, WFC « overlapping », prédiction de pas,
quadrupèdes en une passe, contact des mains, collisions des os à ressort, retargeting.
