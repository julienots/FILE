# Trilili Calc

Calculatrice Android avec un chiffre en plus : le **trilili** (Ŧ), placé entre 4 et 5.

Chiffres : `0 1 2 3 4 Ŧ 5 6 7 8 9` (onze chiffres). Comme pour les dizaines, après 9 vient `10`
(qui vaut onze), puis `11 … 14, 1Ŧ, 15 … 99, 100`.

| Calcul | Résultat trilili | Valeur en décimal |
|---|---|---|
| 4 + 1 | Ŧ | 5 |
| Ŧ + 1 | 5 | 6 |
| 9 + 1 | 10 | 11 |
| Ŧ × 2 | 9 | 10 |
| 99 + 1 | 100 | 121 |

## Version 2 : tout est logique en trilili

- **Calcul** : + − × ÷, parenthèses, puissance, carré, racine, factorielle, π, `Rép`, virgules.
  Résultat en direct. Les écritures qui ne s'arrêtent pas s'affichent `Ŧ.ŦŦŦŦŦŦŦŦ…` (pas d'arrondi trompeur).
  Le **pour-cent est trilili** : x % = x ÷ 100 (trilili), c'est-à-dire ÷ cent vingt et un.
  L'équivalent décimal peut être masqué (toucher la ligne grise).
- **Explication** : n'importe quel calcul est posé pas à pas (addition et soustraction avec retenues,
  multiplication posée, division posée avec la table du diviseur, puissances, racines, factorielles, pour-cent),
  avec l'ordre des priorités pour les calculs longs.
- **Fiche** : la fiche méthodes complète (chiffres, compter jusqu'à 100, valeur des rangs, tables d'addition
  et de multiplication 11×11, méthodes posées, conversions, nombres à virgule, pour-cent, astuces de divisibilité
  et de parité, pièges).
- **Exercices** : 3 niveaux, clavier trilili, score, série et record, correction avec la méthode.
- **Convertir** : décimal ⇄ trilili dans les deux sens, avec la méthode (divisions successives / valeur des rangs).

## Installer
`release/TriliCalc.apk` → ouvrir sur le téléphone (autoriser l'installation d'applis inconnues). Android 5.0 ou plus.

## Construire
```
apt install aapt dalvik-exchange zipalign apksigner
ANDROID_JAR=/chemin/android.jar ./build.sh     # → build/TriliCalc.apk
```
