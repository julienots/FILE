# Cahier des charges : pilotage d'AGR Engine par une IA (MCP)

Demande : « mettre un MCP ou une connexion pour que Claude ou ChatGPT puisse utiliser AGR Engine
comme il utilise Godot ». Référence : les serveurs MCP de Godot (Coding-Solo/godot-mcp, GDAI MCP,
Godot MCP Toolkit).

## Objectif

Une IA connectée fait dans l'éditeur ce qu'un développeur y fait : construire une scène, régler
des composants, écrire des scripts, générer du contenu, lancer le jeu, le tester et regarder le
résultat, sous les yeux de l'utilisateur, sans jamais rien casser qu'un Ctrl+Z ne répare.

## Exigences

| # | Exigence | Statut |
|---|---|---|
| E1 | Protocole MCP à jour (2026-07-28, sans état) et versions à poignée de main (2024-11-05 → 2025-11-25) | ✅ |
| E2 | Transport HTTP local pour Claude Code et les IDE | ✅ |
| E3 | Transport stdio pour Claude Desktop, qui ouvre l'éditeur s'il est fermé | ✅ |
| E4 | Accès depuis l'app Claude (téléphone, web) et ChatGPT : tunnel HTTPS ouvert par l'éditeur en un clic, jeton imposé, adresse prête à copier | ✅ (tunnel réel non testable ici : Cloudflare bloqué par le réseau du bac à sable) |
| E5 | Sécurité : écoute locale seulement, Origin étrangère refusée, jeton en temps constant, fichiers confinés au projet | ✅ |
| E6 | Outils couvrant projet, scènes, entités, composants (réflexion), fichiers, scripts, jeu, captures, annulation | ✅ 40 outils |
| E7 | Tester en jouant : touches tenues, clics sur l'interface du jeu, état lu pendant la partie | ✅ (pas de clic à une position) |
| E8 | Les points forts d'AGR exposés : génération procédurale, control rig | ✅ |
| E9 | Une étape d'annulation par appel ; un appel raté ne laisse rien | ✅ |
| E10 | Erreurs qui permettent à l'IA de se corriger seule (valeurs possibles listées) | ✅ |
| E11 | Panneau dans l'éditeur : état, démarrage, port, jeton, configurations à copier, journal | ✅ |
| E12 | Options de ligne de commande `--mcp`, `--mcp-port`, `--mcp-stdio` | ✅ |
| E13 | Tests unitaires, étape du smoke test, essai avec le SDK MCP officiel | ✅ |
| E14 | Documentation utilisateur (MCP.md), comparaison avec Godot | ✅ |

## Hors périmètre (pour plus tard)

- Clic et glisser à une position de l'écran du jeu.
- Ressources et invites MCP, notifications de progression des appels longs.
- Exécution des outils lourds sur un fil séparé (l'éditeur se fige pendant une grosse érosion).

## Critères d'acceptation vérifiés

- `agr_tests -ts=mcp` : 11 cas, tous passés ; suite complète sans échec.
- `agr_editor --smoke-test` : le serveur démarre, une entité est créée et une capture arrive par
  le protocole dans le vrai éditeur ; aucune erreur de validation graphique.
- SDK Python `mcp` 2.3 contre l'éditeur lancé : 40 outils listés, terrain généré et capturé,
  relais stdio qui ouvre l'éditeur, partie jouée (clic sur « Jouer », héros déplacé de 7,2 m).
