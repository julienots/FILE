package com.superessence.trilili;

import java.math.BigDecimal;
import java.math.BigInteger;
import java.math.RoundingMode;

/**
 * Système de numération "trilili" : 11 chiffres.
 *   0 1 2 3 4 Ŧ 5 6 7 8 9
 * Le chiffre trilili (Ŧ) se place entre 4 et 5. Après 9 on passe aux "dizaines" :
 * "10" vaut onze, "1Ŧ" vaut seize, "99" vaut cent vingt, "100" vaut cent vingt et un.
 */
public final class Trilili {
    public static final char TRILILI = 'Ŧ'; // Ŧ
    public static final int BASE = 11;
    /** Chiffres dans l'ordre de leur valeur (index = valeur). */
    public static final char[] DIGITS = {'0', '1', '2', '3', '4', TRILILI, '5', '6', '7', '8', '9'};
    private static final int FRACTION_DIGITS = 8;

    private Trilili() {}

    public static boolean isDigit(char c) {
        return valueOf(c) >= 0;
    }

    /** Valeur d'un chiffre trilili, ou -1. */
    public static int valueOf(char c) {
        if (c == TRILILI || c == 'T' || c == 't' || c == 'ŧ') return 5;
        if (c >= '0' && c <= '4') return c - '0';
        if (c >= '5' && c <= '9') return c - '0' + 1;
        return -1;
    }

    /** Lit un nombre écrit en trilili (ex. "1Ŧ.3"). */
    public static double parse(String s) {
        s = s.trim();
        boolean neg = false;
        if (s.startsWith("-") || s.startsWith("−")) { neg = true; s = s.substring(1); }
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

    /** Écrit un nombre en trilili. */
    public static String format(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        boolean neg = x < 0;
        BigDecimal bd = new BigDecimal(Math.abs(x));
        BigInteger scaleFactor = BigInteger.valueOf(BASE).pow(FRACTION_DIGITS);
        // Arrondi à FRACTION_DIGITS chiffres après la virgule trilili.
        BigInteger scaled = bd.multiply(new BigDecimal(scaleFactor)).setScale(0, RoundingMode.HALF_EVEN).toBigInteger();
        BigInteger[] qr = scaled.divideAndRemainder(scaleFactor);
        String intPart = toBase(qr[0]);
        StringBuilder frac = new StringBuilder();
        BigInteger rem = qr[1];
        BigInteger b = BigInteger.valueOf(BASE);
        for (int k = FRACTION_DIGITS - 1; k >= 0; k--) {
            BigInteger p = b.pow(k);
            BigInteger[] dr = rem.divideAndRemainder(p);
            frac.append(DIGITS[dr[0].intValue()]);
            rem = dr[1];
        }
        int end = frac.length();
        while (end > 0 && frac.charAt(end - 1) == '0') end--;
        String out = end == 0 ? intPart : intPart + "." + frac.substring(0, end);
        if (neg && !out.equals("0")) out = "-" + out;
        return out;
    }

    private static String toBase(BigInteger n) {
        if (n.signum() == 0) return "0";
        StringBuilder sb = new StringBuilder();
        BigInteger b = BigInteger.valueOf(BASE);
        while (n.signum() > 0) {
            BigInteger[] qr = n.divideAndRemainder(b);
            sb.append(DIGITS[qr[1].intValue()]);
            n = qr[0];
        }
        return sb.reverse().toString();
    }

    /** Équivalent en décimal classique, pour vérifier. */
    public static String formatDecimal(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x)) return "Erreur";
        BigDecimal bd = new BigDecimal(x).setScale(10, RoundingMode.HALF_EVEN).stripTrailingZeros();
        if (bd.compareTo(BigDecimal.ZERO) == 0) return "0";
        String s = bd.abs().compareTo(new BigDecimal("1e15")) >= 0 ? bd.toString() : bd.toPlainString();
        return s;
    }

    // ---------------------------------------------------------------- évaluation

    /**
     * Évalue une expression trilili.
     * Opérateurs : + − × ÷ ^ %  ( )  √  et le suffixe ² ; "π" et "Rép" (dernier résultat).
     */
    public static double eval(String expr, double ans) {
        Parser p = new Parser(expr, ans);
        double v = p.parseExpression();
        p.skipSpaces();
        if (p.pos < p.s.length()) throw new IllegalArgumentException("Symbole inattendu");
        return v;
    }

    private static final class Parser {
        final String s;
        final double ans;
        int pos;

        Parser(String s, double ans) {
            this.s = s;
            this.ans = ans;
        }

        void skipSpaces() {
            while (pos < s.length() && s.charAt(pos) == ' ') pos++;
        }

        boolean eat(char c) {
            skipSpaces();
            if (pos < s.length() && s.charAt(pos) == c) { pos++; return true; }
            return false;
        }

        double parseExpression() {
            double v = parseTerm();
            while (true) {
                if (eat('+')) v += parseTerm();
                else if (eat('−') || eat('-')) v -= parseTerm();
                else return v;
            }
        }

        double parseTerm() {
            double v = parseUnary();
            while (true) {
                if (eat('×') || eat('*')) v *= parseUnary();
                else if (eat('÷') || eat('/')) {
                    double d = parseUnary();
                    if (d == 0) throw new ArithmeticException("Division par zéro");
                    v /= d;
                } else if (startsImplicitFactor()) {
                    v *= parseUnary(); // ex. 2(3) ou 2π ou 2√9
                } else return v;
            }
        }

        boolean startsImplicitFactor() {
            skipSpaces();
            if (pos >= s.length()) return false;
            char c = s.charAt(pos);
            return c == '(' || c == 'π' || c == '√' || s.startsWith("Rép", pos);
        }

        double parseUnary() {
            if (eat('−') || eat('-')) return -parseUnary();
            if (eat('+')) return parseUnary();
            return parsePower();
        }

        double parsePower() {
            double base = parsePostfix();
            if (eat('^')) {
                double e = parseUnary(); // associatif à droite
                double r = Math.pow(base, e);
                if (Double.isNaN(r)) throw new ArithmeticException("Puissance invalide");
                return r;
            }
            return base;
        }

        double parsePostfix() {
            double v = parsePrimary();
            while (true) {
                if (eat('²')) v = v * v;
                else if (eat('%')) v = v / 100.0; // pourcent : divise par cent (cent s'écrit "81" en trilili)
                else if (eat('!')) v = factorial(v);
                else return v;
            }
        }

        double parsePrimary() {
            skipSpaces();
            if (pos >= s.length()) throw new IllegalArgumentException("Expression incomplète");
            char c = s.charAt(pos);
            if (c == '(') {
                pos++;
                double v = parseExpression();
                eat(')'); // parenthèse fermante facultative en fin d'expression
                return v;
            }
            if (c == '√') {
                pos++;
                double v = parseUnary();
                if (v < 0) throw new ArithmeticException("Racine d'un négatif");
                return Math.sqrt(v);
            }
            if (c == 'π') { pos++; return Math.PI; }
            if (s.startsWith("Rép", pos)) { pos += 3; return ans; }
            if (isDigit(c) || c == '.') {
                int start = pos;
                while (pos < s.length() && (isDigit(s.charAt(pos)) || s.charAt(pos) == '.')) pos++;
                String num = s.substring(start, pos);
                if (num.indexOf('.') != num.lastIndexOf('.')) throw new IllegalArgumentException("Nombre invalide");
                if (num.equals(".")) throw new IllegalArgumentException("Nombre invalide");
                return parse(num);
            }
            throw new IllegalArgumentException("Symbole inattendu");
        }

        static double factorial(double v) {
            if (v < 0 || v != Math.floor(v) || v > 170) throw new ArithmeticException("Factorielle invalide");
            double r = 1;
            for (int i = 2; i <= (int) v; i++) r *= i;
            return r;
        }
    }
}
