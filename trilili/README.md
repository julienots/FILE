# Trilili Calc

Calculatrice Android avec deux chiffres en plus : le **trilili** (Ŧ), entre 4 et 5,
et le **psilili** (Ψ), entre 7 et 8.

Chiffres : `0 1 2 3 4 Ŧ 5 6 7 Ψ 8 9` (douze chiffres). Après 9 vient `10` = une douzaine,
puis `100` = une grosse (144), `1000` = une grande grosse (1728).

## Version 4 : calculatrice scientifique fx-12 (façon Casio)

- Écran LCD deux lignes : saisie avec curseur clignotant (◀ ▶ pour corriger), résultat en dessous,
  indicateurs S / A / M / STO / RCL / D-R-G / FIX / SCI. Aperçu du résultat pendant la frappe.
- SHIFT (doré) et ALPHA (rose) ; variables A B C D X Y M, STO / RCL, M+ / M−, Rép, ▲ ▼ rappel des calculs.
- Fonctions : sin cos tan et inverses (DEG / RAD / GRA), log en base douze, ln, 10^, e^, √, ∛, x², x³, x⁻¹,
  x!, nPr, nCr, Abs, Ran#, π, e, ×10ˣ, ∫ (Simpson), d/dx, Σ, %, ◢.
- S⇔D : résultat en fraction trilili. SETUP : Norm, Fix, Sci.
- MODE : STAT (1 et 2 variables, régression + nuage de points), EQN (degré 2 avec Δ expliqué,
  degré 3, systèmes 2 et 3 inconnues par Cramer), TABLE (tableau de valeurs + courbe), BASE-N.

## Version 3

- **Psilili (Ψ)** : 12 chiffres, donc ½ = 0.5, ⅓ = 0.4, ¼ = 0.3 tombent juste, et 5 + 5 = 10.
- **Théorème de trilili** (démontré dans la fiche) : le carré de tout entier qui finit par 1, Ŧ, 6 ou 9
  finit par 1. Corollaire : un carré finit toujours par 0, 1, 4 ou Ψ. L'explication de chaque carré le vérifie.
- **Nouvel opérateur, l'escalier ◢** : `a ◢ b = a + (a+1) + … + b` (priorité de × et ÷), expliqué par la
  méthode des deux escaliers. `1 ◢ 4 = 8`, `1 ◢ 100 = 5050` (comme Gauss).

| Calcul | Résultat trilili | Valeur en décimal |
|---|---|---|
| 4 + 1 | Ŧ | 5 |
| 7 + 1 | Ψ | 9 |
| 5 + 5 | 10 | 12 |
| 10 ÷ 2 | 5 | 6 |
| 99 + 1 | 100 | 144 |
| 1 ◢ 4 | 8 | 10 |

## Version 2

- **Calcul** : + − × ÷, parenthèses, puissance, carré, racine, factorielle, π, `Rép`, virgules.
  Résultat en direct. Les écritures qui ne s'arrêtent pas s'affichent `Ŧ.ŦŦŦŦŦŦŦŦ…` (pas d'arrondi trompeur).
  Le **pour-cent est trilili** : x % = x ÷ 100 (trilili), c'est-à-dire ÷ 144.
  L'équivalent décimal peut être masqué (toucher la ligne grise).
- **Explication** : n'importe quel calcul est posé pas à pas (addition et soustraction avec retenues,
  multiplication posée, division posée avec la table du diviseur, puissances, racines, factorielles, pour-cent),
  avec l'ordre des priorités pour les calculs longs.
- **Fiche** : la fiche méthodes complète (chiffres, compter jusqu'à 100, valeur des rangs, tables d'addition
  et de multiplication 12×12, méthodes posées, conversions, nombres à virgule, pour-cent, astuces de divisibilité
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
