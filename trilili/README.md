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

Fonctions : + − × ÷, parenthèses, puissance `^`, carré, racine, factorielle, pourcent, π,
`Rép` (dernier résultat), nombres à virgule, résultat en direct, équivalent décimal,
convertisseur décimal → trilili, historique enregistré.

## Installer
`release/TriliCalc.apk` → ouvrir sur le téléphone (autoriser l'installation d'applis inconnues). Android 5.0 ou plus.

## Construire
```
apt install aapt dalvik-exchange zipalign apksigner
ANDROID_JAR=/chemin/android.jar ./build.sh     # → build/TriliCalc.apk
```
