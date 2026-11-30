package com.superessence.trilili;

import java.util.ArrayList;
import java.util.List;
import java.util.Random;

/**
 * Analyse et évalue une expression écrite en trilili (base douze), en notant chaque étape
 * (dans l'ordre des priorités) pour pouvoir l'expliquer ensuite.
 *
 * Opérateurs : + − × ÷ ^ ( ) √ ∛ ² ³ ⁻¹ ! %  nPr nCr  et l'escalier ◢.
 * Fonctions : sin cos tan (et inverses), log (base 10 trilili = douze), ln, Abs, ∫, d/dx, Σ, Ran#.
 * Constantes : π, e, Rép (dernier résultat), variables A B C D X Y M.
 * Le pourcent est un "pour-cent trilili" : x % = x ÷ 100 (trilili), soit x ÷ 144 (une grosse).
 * L'escalier : a ◢ b = a + (a+1) + … + b (somme de tous les nombres entiers de a à b).
 */
public final class Expr {

    /** Symbole de l'escalier. */
    public static final char STAIRS = '◢'; // ◢

    // Codes internes (zone privée Unicode) : un caractère par fonction, suivi de '('.
    public static final char F_SIN = '', F_COS = '', F_TAN = '';
    public static final char F_ASIN = '', F_ACOS = '', F_ATAN = '';
    public static final char F_LOG = '', F_LN = '', F_ABS = '';
    public static final char F_INT = '', F_DER = '', F_SUM = '';
    public static final char F_CBRT = '';
    public static final char RAN = '', CONST_E = '';
    public static final char NPR = '', NCR = '';
    public static final String VARS = "ABCDXYM";

    /** Modes d'angle. */
    public static final int DEG = 0, RAD = 1, GRA = 2;

    /** Contexte de calcul : dernier résultat, variables, mode d'angle. */
    public static final class Env {
        public double ans;
        public final double[] vars = new double[VARS.length()];
        public int angle = DEG;
        public Random rnd = new Random();

        public Env() {}

        public Env(double ans) { this.ans = ans; }

        Env copy() {
            Env e = new Env(ans);
            System.arraycopy(vars, 0, e.vars, 0, vars.length);
            e.angle = angle;
            e.rnd = rnd;
            return e;
        }
    }

    /** Une étape du calcul. op : '+', '-', '*', '/', '^', 'r', 's', 'c' (cube), 'i' (inverse), '!', '%', 'e' (escalier), 'P', 'C', 'f' (fonction). */
    public static final class Step {
        public final char op;
        public final double a, b, result;
        public final String name;

        Step(char op, double a, double b, double result) {
            this(op, a, b, result, null);
        }

        Step(char op, double a, double b, double result, String name) {
            this.op = op;
            this.a = a;
            this.b = b;
            this.result = result;
            this.name = name;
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
                case 'c': return A + "³ = " + A + " × " + A + " × " + A + " = " + R;
                case 'i': return A + "⁻¹ = 1 ÷ " + A + " = " + R;
                case '!': return A + "! = " + R;
                case '%': return A + " % = " + A + " ÷ 100 = " + R;
                case 'e': return A + " ◢ " + B + " = " + R;
                case 'P': return A + "P" + B + " = " + R;
                case 'C': return A + "C" + B + " = " + R;
                case 'f': return name + "(" + A + ") = " + R;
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
    private final Env env;
    private final List<Step> steps = new ArrayList<Step>();
    private final boolean record;
    private int pos;

    private Expr(String s, Env env, boolean record) {
        this.s = s;
        this.env = env;
        this.record = record;
    }

    public static double eval(String expr, double ans) {
        return evaluate(expr, new Env(ans)).value;
    }

    public static Result evaluate(String expr, double ans) {
        return evaluate(expr, new Env(ans));
    }

    public static Result evaluate(String expr, Env env) {
        return run(expr, env, true);
    }

    public static double eval(String expr, Env env) {
        return run(expr, env, false).value;
    }

    private static Result run(String expr, Env env, boolean record) {
        if (expr.trim().length() == 0) throw new IllegalArgumentException("Syntax ERROR");
        Expr p = new Expr(expr, env, record);
        double v = p.parseExpression();
        p.skipSpaces();
        if (p.pos < p.s.length()) throw new IllegalArgumentException("Syntax ERROR");
        if (Double.isNaN(v) || Double.isInfinite(v)) throw new ArithmeticException("Math ERROR");
        return new Result(v, p.steps);
    }

    private double record(char op, double a, double b, double r) {
        return record(op, a, b, r, null);
    }

    private double record(char op, double a, double b, double r, String name) {
        if (Double.isNaN(r) || Double.isInfinite(r)) throw new ArithmeticException("Math ERROR");
        if (Math.abs(r) < 1e-13 && r != 0 && op != 'f') r = 0;
        if (record) steps.add(new Step(op, a, b, r, name));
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

    private boolean eat(String t) {
        skipSpaces();
        if (s.startsWith(t, pos)) { pos += t.length(); return true; }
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
                if (d == 0) throw new ArithmeticException("Math ERROR : division par zéro");
                v = record('/', v, d, v / d);
            } else if (eat(STAIRS)) {
                double b = parseUnary();
                v = record('e', v, b, stairs(v, b));
            } else if (startsImplicitFactor()) {
                double b = parseUnary(); // 2(3) , 2π , 2√9 , 2sin(…) , 3A
                v = record('*', v, b, v * b);
            } else return v;
        }
    }

    private boolean startsImplicitFactor() {
        skipSpaces();
        if (pos >= s.length()) return false;
        char c = s.charAt(pos);
        return c == '(' || c == 'π' || c == '√' || c == CONST_E || c == RAN || isFunction(c)
                || VARS.indexOf(c) >= 0 || s.startsWith("Rép", pos);
    }

    private static boolean isFunction(char c) {
        return (c >= '' && c <= '') || c == F_CBRT;
    }

    private double parseUnary() {
        if (eat(Trilili.MINUS) || eat('-')) return -parseUnary();
        if (eat('+')) return parseUnary();
        return parseComb();
    }

    /** nPr et nCr : priorité plus forte que × et ÷ (comme sur les Casio). */
    private double parseComb() {
        double v = parsePower();
        while (true) {
            if (eat(NPR)) { double r = parsePower(); v = record('P', v, r, perm(v, r)); }
            else if (eat(NCR)) { double r = parsePower(); v = record('C', v, r, comb(v, r)); }
            else return v;
        }
    }

    private double parsePower() {
        double base = parsePostfix();
        if (eat('^')) {
            double e = parseUnary(); // associatif à droite
            double r = Math.pow(base, e);
            if (Double.isNaN(r)) throw new ArithmeticException("Math ERROR : puissance invalide");
            return record('^', base, e, r);
        }
        return base;
    }

    private double parsePostfix() {
        double v = parsePrimary();
        while (true) {
            if (eat('²')) v = record('s', v, 0, v * v);
            else if (eat('³')) v = record('c', v, 0, v * v * v);
            else if (eat("⁻¹")) {
                if (v == 0) throw new ArithmeticException("Math ERROR : 1 ÷ 0");
                v = record('i', v, 0, 1 / v);
            }
            else if (eat('%')) v = record('%', v, 0, v / 144.0); // 100 trilili = une grosse = 144
            else if (eat('!')) v = record('!', v, 0, factorial(v));
            else return v;
        }
    }

    private double toRad(double x) {
        return env.angle == DEG ? Math.toRadians(x) : env.angle == GRA ? x * Math.PI / 200 : x;
    }

    private double fromRad(double x) {
        return env.angle == DEG ? Math.toDegrees(x) : env.angle == GRA ? x * 200 / Math.PI : x;
    }

    /** Arrondit les résultats trigonométriques presque entiers (sin 180° = 0 et pas 1.2E−16). */
    private static double clean(double v) {
        double r = Math.rint(v);
        return Math.abs(v - r) < 1e-12 ? r : v;
    }

    private double parsePrimary() {
        skipSpaces();
        if (pos >= s.length()) throw new IllegalArgumentException("Syntax ERROR");
        char c = s.charAt(pos);
        if (c == '(') {
            pos++;
            double v = parseExpression();
            eat(')'); // parenthèse fermante facultative en fin d'expression (comme Casio)
            return v;
        }
        if (c == '√' || c == F_CBRT) {
            pos++;
            double v = c == F_CBRT ? parseParenArg() : parseUnary();
            if (c == F_CBRT) return record('f', v, 0, Math.cbrt(v), "∛");
            if (v < 0) throw new ArithmeticException("Math ERROR : racine d'un négatif");
            return record('r', v, 0, Math.sqrt(v));
        }
        if (c == F_INT || c == F_DER || c == F_SUM) {
            pos++;
            return calculus(c);
        }
        if (isFunction(c)) {
            pos++;
            double x = parseParenArg();
            double r;
            String name;
            switch (c) {
                case F_SIN: name = "sin"; r = clean(Math.sin(toRad(x))); break;
                case F_COS: name = "cos"; r = clean(Math.cos(toRad(x))); break;
                case F_TAN:
                    name = "tan";
                    if (Math.abs(Math.cos(toRad(x))) < 1e-15) throw new ArithmeticException("Math ERROR : tan non définie");
                    r = clean(Math.tan(toRad(x)));
                    break;
                case F_ASIN:
                    name = "sin⁻¹";
                    if (Math.abs(x) > 1) throw new ArithmeticException("Math ERROR : sin⁻¹ entre −1 et 1");
                    r = clean(fromRad(Math.asin(x)));
                    break;
                case F_ACOS:
                    name = "cos⁻¹";
                    if (Math.abs(x) > 1) throw new ArithmeticException("Math ERROR : cos⁻¹ entre −1 et 1");
                    r = clean(fromRad(Math.acos(x)));
                    break;
                case F_ATAN: name = "tan⁻¹"; r = clean(fromRad(Math.atan(x))); break;
                case F_LOG:
                    name = "log";
                    if (x <= 0) throw new ArithmeticException("Math ERROR : log d'un nombre ≤ 0");
                    r = clean(Math.log(x) / Math.log(Trilili.BASE)); // log en base 10 trilili = douze
                    break;
                case F_LN:
                    name = "ln";
                    if (x <= 0) throw new ArithmeticException("Math ERROR : ln d'un nombre ≤ 0");
                    r = Math.log(x);
                    break;
                case F_ABS: name = "Abs"; r = Math.abs(x); break;
                default: throw new IllegalArgumentException("Syntax ERROR");
            }
            return record('f', x, 0, r, name);
        }
        if (c == 'π') { pos++; return Math.PI; }
        if (c == CONST_E) { pos++; return Math.E; }
        if (c == RAN) { pos++; return Math.floor(env.rnd.nextDouble() * 1728) / 1728.0; } // 3 chiffres trilili
        if (VARS.indexOf(c) >= 0) { pos++; return env.vars[VARS.indexOf(c)]; }
        if (s.startsWith("Rép", pos)) { pos += 3; return env.ans; }
        if (Trilili.isDigit(c) || c == '.') {
            int start = pos;
            while (pos < s.length() && (Trilili.isDigit(s.charAt(pos)) || s.charAt(pos) == '.')) pos++;
            String num = s.substring(start, pos);
            if (num.indexOf('.') != num.lastIndexOf('.') || num.equals(".")) throw new IllegalArgumentException("Syntax ERROR");
            if (pos < s.length() && s.charAt(pos) == '…') pos++; // écriture qui continue
            return Trilili.parse(num);
        }
        throw new IllegalArgumentException("Syntax ERROR");
    }

    /** Lit "( expression )" juste après le nom d'une fonction. */
    private double parseParenArg() {
        if (!eat('(')) return parseUnary();
        double v = parseExpression();
        eat(')');
        return v;
    }

    // ------------------------------------------------------------------ ∫ , d/dx , Σ

    /** Découpe les arguments "(a, b, c)" au niveau supérieur, à partir de pos (sur la parenthèse ouvrante). */
    private List<String> rawArgs() {
        if (!eat('(')) throw new IllegalArgumentException("Syntax ERROR");
        List<String> args = new ArrayList<String>();
        int depth = 0, start = pos;
        while (pos < s.length()) {
            char c = s.charAt(pos);
            if (c == '(') depth++;
            else if (c == ')') {
                if (depth == 0) { args.add(s.substring(start, pos)); pos++; return args; }
                depth--;
            } else if (c == ',' && depth == 0) {
                args.add(s.substring(start, pos));
                start = pos + 1;
            }
            pos++;
        }
        args.add(s.substring(start)); // parenthèse finale oubliée
        return args;
    }

    private double sub(String expr, double x) {
        Env e = env.copy();
        e.vars[VARS.indexOf('X')] = x;
        return run(expr, e, false).value;
    }

    private double calculus(char kind) {
        List<String> a = rawArgs();
        final String body = a.get(0);
        if (kind == F_DER) {
            if (a.size() != 2) throw new IllegalArgumentException("Syntax ERROR : d/dx(f(X), a)");
            double x0 = run(a.get(1), env.copy(), false).value;
            double h = 1e-4 * Math.max(1, Math.abs(x0));
            // différences centrées d'ordre 4
            double d = (-sub(body, x0 + 2 * h) + 8 * sub(body, x0 + h) - 8 * sub(body, x0 - h) + sub(body, x0 - 2 * h)) / (12 * h);
            d = clean(Math.rint(d * 1e8) / 1e8);
            return record('f', x0, 0, d, "d/dx");
        }
        if (a.size() != 3) throw new IllegalArgumentException(kind == F_INT ? "Syntax ERROR : ∫(f(X), a, b)" : "Syntax ERROR : Σ(f(X), a, b)");
        double lo = run(a.get(1), env.copy(), false).value, hi = run(a.get(2), env.copy(), false).value;
        if (kind == F_SUM) {
            if (lo != Math.floor(lo) || hi != Math.floor(hi)) throw new ArithmeticException("Math ERROR : Σ avec des bornes entières");
            if (hi - lo > 100000) throw new ArithmeticException("Math ERROR : trop de termes");
            double sum = 0;
            for (double k = lo; k <= hi; k++) sum += sub(body, k);
            return record('f', lo, hi, sum, "Σ");
        }
        // Simpson adaptatif
        double r = adaptiveSimpson(body, lo, hi, 1e-10, 18);
        r = clean(Math.rint(r * 1e9) / 1e9);
        return record('f', lo, hi, r, "∫");
    }

    private double adaptiveSimpson(String f, double a, double b, double eps, int depth) {
        double fa = sub(f, a), fb = sub(f, b), m = (a + b) / 2, fm = sub(f, m);
        double whole = (b - a) / 6 * (fa + 4 * fm + fb);
        return simpsonRec(f, a, b, fa, fb, fm, whole, eps, depth);
    }

    private double simpsonRec(String f, double a, double b, double fa, double fb, double fm, double whole, double eps, int depth) {
        double m = (a + b) / 2, lm = (a + m) / 2, rm = (m + b) / 2;
        double flm = sub(f, lm), frm = sub(f, rm);
        double left = (m - a) / 6 * (fa + 4 * flm + fm), right = (b - m) / 6 * (fm + 4 * frm + fb);
        if (depth <= 0 || Math.abs(left + right - whole) <= 15 * eps) return left + right + (left + right - whole) / 15;
        return simpsonRec(f, a, m, fa, fm, flm, left, eps / 2, depth - 1) + simpsonRec(f, m, b, fm, fb, frm, right, eps / 2, depth - 1);
    }

    // ------------------------------------------------------------------ fonctions entières

    /** a ◢ b : somme des entiers de a à b (dans un sens ou dans l'autre). Formule : nombre de marches × (a + b) ÷ 2. */
    public static double stairs(double a, double b) {
        if (a != Math.floor(a) || b != Math.floor(b)) throw new ArithmeticException("Math ERROR : ◢ demande des nombres entiers");
        double steps = Math.abs(b - a) + 1;
        return steps * (a + b) / 2;
    }

    static double factorial(double v) {
        if (v < 0 || v != Math.floor(v) || v > 170) throw new ArithmeticException("Math ERROR : factorielle invalide");
        double r = 1;
        for (int i = 2; i <= (int) v; i++) r *= i;
        return r;
    }

    static double perm(double n, double r) {
        if (n != Math.floor(n) || r != Math.floor(r) || n < 0 || r < 0 || r > n) throw new ArithmeticException("Math ERROR : nPr invalide");
        double p = 1;
        for (double k = n - r + 1; k <= n; k++) p *= k;
        return p;
    }

    static double comb(double n, double r) {
        if (n != Math.floor(n) || r != Math.floor(r) || n < 0 || r < 0 || r > n) throw new ArithmeticException("Math ERROR : nCr invalide");
        r = Math.min(r, n - r);
        double c = 1;
        for (int k = 1; k <= r; k++) c = c * (n - r + k) / k;
        return Math.rint(c);
    }
}
