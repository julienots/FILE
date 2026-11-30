package com.superessence.trilili;

import java.math.BigDecimal;
import java.math.BigInteger;
import java.math.RoundingMode;

/**
 * Système de numération "trilili" : douze chiffres.
 *   0 1 2 3 4 Ŧ 5 6 7 Ψ 8 9
 * Le trilili (Ŧ) se place entre 4 et 5, le psilili (Ψ) entre 7 et 8.
 * Après 9 on passe aux "dizaines trilili" : "10" vaut douze (une douzaine),
 * "100" vaut cent quarante-quatre (une grosse), "1000" vaut 1728 (une grande grosse).
 */
public final class Trilili {
    public static final char TRILILI = 'Ŧ'; // Ŧ
    public static final String T = String.valueOf(TRILILI);
    public static final char PSILILI = '\u03A8'; // Ψ
    public static final String P = String.valueOf(PSILILI);
    public static final char MINUS = '−';
    public static final int BASE = 12;
    /** Noms (en décimal) de la base et de ses puissances. */
    public static final String BASE_WORD = "douze";
    /** Chiffres dans l'ordre de leur valeur (index = valeur). */
    public static final char[] DIGITS = {'0', '1', '2', '3', '4', TRILILI, '5', '6', '7', PSILILI, '8', '9'};
    public static final int FRACTION_DIGITS = 8;

    private Trilili() {}

    public static boolean isDigit(char c) {
        return valueOf(c) >= 0;
    }

    /** Valeur d'un chiffre trilili, ou -1. (T et P acceptés comme raccourcis clavier de Ŧ et Ψ.) */
    public static int valueOf(char c) {
        if (c == TRILILI || c == 'T' || c == 't' || c == '\u0167') return 5;
        if (c == PSILILI || c == 'P' || c == 'p' || c == '\u03C8') return 9;
        if (c >= '0' && c <= '4') return c - '0';
        if (c >= '5' && c <= '7') return c - '0' + 1;
        if (c == '8' || c == '9') return c - '0' + 2;
        return -1;
    }

    public static char digit(int value) {
        return DIGITS[value];
    }

    /** Lit un nombre écrit en trilili (ex. "1Ŧ.3"). */
    public static double parse(String s) {
        s = s.trim().replace(',', '.').replace("\u2026", "");
        boolean neg = false;
        if (s.startsWith("-") || s.startsWith(String.valueOf(MINUS))) { neg = true; s = s.substring(1); }
        if (s.length() == 0 || s.equals(".")) throw new IllegalArgumentException("Nombre vide");
        double v = 0;
        int i = 0;
        for (; i < s.length() && s.charAt(i) != '.'; i++) {
            int d = valueOf(s.charAt(i));
            if (d < 0) throw new IllegalArgumentException("Chiffre invalide : " + s.charAt(i));
            v = v * BASE + d;
        }
        if (i < s.length()) {
            double scale = 1.0 / BASE;
            for (i++; i < s.length(); i++) {
                int d = valueOf(s.charAt(i));
                if (d < 0) throw new IllegalArgumentException("Chiffre invalide : " + s.charAt(i));
                v += d * scale;
                scale /= BASE;
            }
        }
        return neg ? -v : v;
    }

    /** Écrit un nombre en trilili (signe moins typographique). */
    public static String format(double x) {
        return format(x, FRACTION_DIGITS);
    }

    public static String format(double x, int fractionDigits) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        boolean neg = x < 0;
        BigDecimal bd = new BigDecimal(Math.abs(x));
        BigInteger b = BigInteger.valueOf(BASE);
        BigInteger scaleFactor = b.pow(fractionDigits);
        BigInteger scaled = bd.multiply(new BigDecimal(scaleFactor)).setScale(0, RoundingMode.HALF_EVEN).toBigInteger();
        BigInteger[] qr = scaled.divideAndRemainder(scaleFactor);
        String intPart = toBase(qr[0]);
        StringBuilder frac = new StringBuilder();
        BigInteger rem = qr[1];
        for (int k = fractionDigits - 1; k >= 0; k--) {
            BigInteger[] dr = rem.divideAndRemainder(b.pow(k));
            frac.append(DIGITS[dr[0].intValue()]);
            rem = dr[1];
        }
        int end = frac.length();
        while (end > 0 && frac.charAt(end - 1) == '0') end--;
        String out = end == 0 ? intPart : intPart + "." + frac.substring(0, end);
        if (neg && !out.equals("0")) out = MINUS + out;
        return out;
    }

    /**
     * Affichage : si l'écriture trilili ne s'arrête pas (ex. la moitié de 10 = Ŧ.ŦŦŦ…),
     * on montre les 8 premiers chiffres suivis de « … » au lieu d'arrondir.
     */
    public static String show(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        double ax = Math.abs(x);
        if (ax >= Math.pow(BASE, 12) || (ax > 0 && ax < Math.pow(BASE, -6))) return sci(x, 8);
        String exact = format(x, FRACTION_DIGITS + 4);
        int p = exact.indexOf('.');
        if (p < 0 || exact.length() - p - 1 <= FRACTION_DIGITS) return format(x);
        // tronquer (sans arrondir) à FRACTION_DIGITS chiffres
        ax = Math.abs(x);
        double scale = Math.pow(BASE, FRACTION_DIGITS);
        double tr = Math.floor(ax * scale + 1e-7) / scale;
        String out = format(tr);
        if (out.indexOf('.') < 0) out += ".";
        while (out.length() - out.indexOf('.') - 1 < FRACTION_DIGITS) out += "0";
        return (x < 0 ? String.valueOf(MINUS) : "") + out + "\u2026";
    }

    /** Lettre de la notation scientifique trilili : 1.5E3 = 1.5 × 10^3 (10 = douze). */
    public static final String EXP = "E";

    /** Notation scientifique trilili : mantisse entre 1 et 10 (douze), puis E et l'exposant en trilili. */
    public static String sci(double x, int digits) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        if (x == 0) return format(0, digits) + EXP + "0";
        double ax = Math.abs(x);
        int e = (int) Math.floor(Math.log(ax) / Math.log(BASE));
        double m = ax / Math.pow(BASE, e);
        String ms = format(m, digits);
        if (ms.startsWith("10")) { e++; ms = format(ax / Math.pow(BASE, e), digits); }
        if (m < 1) { e--; ms = format(ax / Math.pow(BASE, e), digits); }
        return (x < 0 ? String.valueOf(MINUS) : "") + ms + EXP + toBase(e);
    }

    /** Mode FIX : exactement n chiffres après la virgule (arrondi). */
    public static String fix(double x, int n) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        if (Math.abs(x) >= Math.pow(BASE, 12)) return sci(x, n);
        String s = format(x, n);
        if (n == 0) return s;
        if (s.indexOf('.') < 0) s += ".";
        while (s.length() - s.indexOf('.') - 1 < n) s += "0";
        return s;
    }

    /** Fraction p/q (en trilili) égale à x, ou null si x n'est pas une fraction simple. */
    public static String fraction(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x) || x == Math.rint(x) || Math.abs(x) > 1e12) return null;
        double ax = Math.abs(x), h0 = 0, h1 = 1, k0 = 1, k1 = 0, v = ax;
        for (int i = 0; i < 40; i++) {
            double a = Math.floor(v);
            double h2 = a * h1 + h0, k2 = a * k1 + k0;
            h0 = h1; h1 = h2; k0 = k1; k1 = k2;
            if (k1 > 20736 || h1 > 1e12) return null; // dénominateur ≤ 10000 (trilili), comme une Casio
            if (Math.abs(h1 / k1 - ax) <= 1e-12 * Math.max(1, ax)) {
                return (x < 0 ? String.valueOf(MINUS) : "") + toBase((long) h1) + "/" + toBase((long) k1);
            }
            double f = v - a;
            if (f < 1e-15) break;
            v = 1 / f;
        }
        return null;
    }

    /** Vrai si x s'écrit exactement (à 1e-9 près) avec au plus FRACTION_DIGITS chiffres trilili. */
    public static boolean isExact(double x) {
        double back = parse(format(x));
        return Math.abs(back - x) <= 1e-9 * Math.max(1, Math.abs(x));
    }

    public static String toBase(BigInteger n) {
        if (n.signum() == 0) return "0";
        boolean neg = n.signum() < 0;
        n = n.abs();
        StringBuilder sb = new StringBuilder();
        BigInteger b = BigInteger.valueOf(BASE);
        while (n.signum() > 0) {
            BigInteger[] qr = n.divideAndRemainder(b);
            sb.append(DIGITS[qr[1].intValue()]);
            n = qr[0];
        }
        if (neg) sb.append(MINUS);
        return sb.reverse().toString();
    }

    public static String toBase(long n) {
        return toBase(BigInteger.valueOf(n));
    }

    /** Équivalent en décimal classique, pour vérifier. */
    public static String formatDecimal(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        if (x != 0 && Math.abs(x) < 1e-6) return String.format(java.util.Locale.FRANCE, "%.6e", x).replace('-', MINUS);
        BigDecimal bd = new BigDecimal(x).setScale(10, RoundingMode.HALF_EVEN).stripTrailingZeros();
        if (bd.compareTo(BigDecimal.ZERO) == 0) return "0";
        String s = bd.abs().compareTo(new BigDecimal("1e15")) >= 0 ? bd.toString() : bd.toPlainString();
        return s.replace('-', MINUS);
    }

    /** Nom en français de la valeur d'un chiffre (pour les explications). */
    public static String digitName(int value) {
        String[] n = {"zéro", "un", "deux", "trois", "quatre", "trilili", "cinq", "six", "sept", "psilili", "huit", "neuf"};
        return n[value];
    }
}
