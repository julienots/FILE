package com.superessence.trilili;

import java.util.ArrayList;
import java.util.List;

/**
 * Analyse et évalue une expression écrite en trilili, en notant chaque étape
 * (dans l'ordre des priorités) pour pouvoir l'expliquer ensuite.
 *
 * Opérateurs : + − × ÷ ^ ( ) √ ² ! %   constantes : π, Rép (dernier résultat).
 * Le pourcent est un "pour-cent trilili" : x % = x ÷ 100 (trilili), soit x ÷ 121 en décimal.
 */
public final class Expr {

    /** Une étape du calcul. op : '+', '-', '*', '/', '^', 'r' (racine), 's' (carré), '!', '%', 'n' (opposé). */
    public static final class Step {
        public final char op;
        public final double a, b, result;

        Step(char op, double a, double b, double result) {
            this.op = op;
            this.a = a;
            this.b = b;
            this.result = result;
        }

        public String describe() {
            String A = Trilili.show(a), B = Trilili.show(b), R = Trilili.show(result);
            switch (op) {
                case '+': return A + " + " + B + " = " + R;
                case '-': return A + " − " + B + " = " + R;
                case '*': return A + " × " + B + " = " + R;
                case '/': return A + " ÷ " + B + " = " + R;
                case '^': return A + " ^ " + B + " = " + R;
                case 'r': return "√" + A + " = " + R;
                case 's': return A + "² = " + A + " × " + A + " = " + R;
                case '!': return A + "! = " + R;
                case '%': return A + " % = " + A + " ÷ 100 = " + R;
                case 'n': return "−(" + A + ") = " + R;
                default: return R;
            }
        }
    }

    public static final class Result {
        public final double value;
        public final List<Step> steps;

        Result(double value, List<Step> steps) {
            this.value = value;
            this.steps = steps;
        }
    }

    private final String s;
    private final double ans;
    private final List<Step> steps = new ArrayList<Step>();
    private int pos;

    private Expr(String s, double ans) {
        this.s = s;
        this.ans = ans;
    }

    public static double eval(String expr, double ans) {
        return evaluate(expr, ans).value;
    }

    public static Result evaluate(String expr, double ans) {
        Expr p = new Expr(expr, ans);
        double v = p.parseExpression();
        p.skipSpaces();
        if (p.pos < p.s.length()) throw new IllegalArgumentException("Symbole inattendu");
        if (Double.isNaN(v) || Double.isInfinite(v)) throw new ArithmeticException("Résultat trop grand");
        return new Result(v, p.steps);
    }

    private double record(char op, double a, double b, double r) {
        if (Double.isNaN(r) || Double.isInfinite(r)) throw new ArithmeticException("Résultat trop grand");
        steps.add(new Step(op, a, b, r));
        return r;
    }

    private void skipSpaces() {
        while (pos < s.length() && s.charAt(pos) == ' ') pos++;
    }

    private boolean eat(char c) {
        skipSpaces();
        if (pos < s.length() && s.charAt(pos) == c) { pos++; return true; }
        return false;
    }

    private double parseExpression() {
        double v = parseTerm();
        while (true) {
            if (eat('+')) { double b = parseTerm(); v = record('+', v, b, v + b); }
            else if (eat(Trilili.MINUS) || eat('-')) { double b = parseTerm(); v = record('-', v, b, v - b); }
            else return v;
        }
    }

    private double parseTerm() {
        double v = parseUnary();
        while (true) {
            if (eat('×') || eat('*')) { double b = parseUnary(); v = record('*', v, b, v * b); }
            else if (eat('÷') || eat('/')) {
                double d = parseUnary();
                if (d == 0) throw new ArithmeticException("Division par zéro");
                v = record('/', v, d, v / d);
            } else if (startsImplicitFactor()) {
                double b = parseUnary(); // 2(3) , 2π , 2√9
                v = record('*', v, b, v * b);
            } else return v;
        }
    }

    private boolean startsImplicitFactor() {
        skipSpaces();
        if (pos >= s.length()) return false;
        char c = s.charAt(pos);
        return c == '(' || c == 'π' || c == '√' || s.startsWith("Rép", pos);
    }

    private double parseUnary() {
        if (eat(Trilili.MINUS) || eat('-')) {
            double v = parseUnary();
            return -v;
        }
        if (eat('+')) return parseUnary();
        return parsePower();
    }

    private double parsePower() {
        double base = parsePostfix();
        if (eat('^')) {
            double e = parseUnary(); // associatif à droite
            double r = Math.pow(base, e);
            if (Double.isNaN(r)) throw new ArithmeticException("Puissance invalide");
            return record('^', base, e, r);
        }
        return base;
    }

    private double parsePostfix() {
        double v = parsePrimary();
        while (true) {
            if (eat('²')) v = record('s', v, 0, v * v);
            else if (eat('%')) v = record('%', v, 0, v / 121.0); // 100 trilili = 121
            else if (eat('!')) v = record('!', v, 0, factorial(v));
            else return v;
        }
    }

    private double parsePrimary() {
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
            return record('r', v, 0, Math.sqrt(v));
        }
        if (c == 'π') { pos++; return Math.PI; }
        if (s.startsWith("Rép", pos)) { pos += 3; return ans; }
        if (Trilili.isDigit(c) || c == '.') {
            int start = pos;
            while (pos < s.length() && (Trilili.isDigit(s.charAt(pos)) || s.charAt(pos) == '.')) pos++;
            String num = s.substring(start, pos);
            if (num.indexOf('.') != num.lastIndexOf('.') || num.equals(".")) throw new IllegalArgumentException("Nombre invalide");
            if (pos < s.length() && s.charAt(pos) == '\u2026') pos++; // écriture qui continue
            return Trilili.parse(num);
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
