package com.superessence.trilili;

import java.util.Random;

/** Générateur d'exercices de calcul trilili. */
public final class Quiz {
    public static final String[] LEVELS = {"Facile", "Moyen", "Difficile"};

    public static final class Question {
        public final String text;
        public final double answer;
        public final String explanation; // HTML

        Question(String text, double answer, String explanation) {
            this.text = text;
            this.answer = answer;
            this.explanation = explanation;
        }

        public boolean check(String typed) {
            try {
                return Math.abs(Trilili.parse(typed) - answer) < 1e-9;
            } catch (RuntimeException e) {
                return false;
            }
        }
    }

    private final Random rnd;

    public Quiz(long seed) {
        rnd = new Random(seed);
    }

    private int r(int lo, int hi) { // inclus
        return lo + rnd.nextInt(hi - lo + 1);
    }

    private static String t(long v) {
        return Trilili.toBase(v);
    }

    public Question next(int level) {
        int kind;
        switch (level) {
            case 0: kind = r(0, 3); break;
            case 1: kind = r(4, 9); break;
            default: kind = r(10, 15); break;
        }
        switch (kind) {
            case 0: { // suivant
                int n = r(1, 70);
                return new Question("Quel nombre vient juste après " + t(n) + " ?", n + 1,
                        "<p>On ajoute 1 au chiffre des unités. Si c'est un 9, il devient 0 et on ajoute 1 à la dizaine. "
                                + "N'oublie pas le " + Trilili.T + " entre 4 et 5 et le " + Trilili.P + " entre 7 et 8.</p><p><b>" + t(n) + " → " + t(n + 1) + "</b></p>");
            }
            case 1: { // précédent
                int n = r(2, 70);
                return new Question("Quel nombre vient juste avant " + t(n) + " ?", n - 1,
                        "<p>On enlève 1 au chiffre des unités. Si c'est un 0, il devient 9 et on enlève 1 à la dizaine.</p><p><b>"
                                + t(n - 1) + " ← " + t(n) + "</b></p>");
            }
            case 2: { int a = r(0, 11), b = r(0, 11); return op('+', a, b); }
            case 3: { int a = r(3, 18), b = r(0, Math.min(a, 11)); return op('-', a, b); }
            case 4: { int a = r(12, 100), b = r(12, 70); return op('+', a, b); }
            case 5: { int a = r(2, 11), b = r(2, 11); return op('*', a, b); }
            case 6: { int a = r(30, 120), b = r(5, a); return op('-', a, b); }
            case 7: { // conversion décimal → trilili
                int n = r(13, 150);
                return new Question("Écris en trilili le nombre décimal " + n, n, Methods.decToTri(n));
            }
            case 8: { // conversion trilili → décimal : réponse en trilili quand même ? non : on demande la valeur de rang
                int n = r(12, 120);
                int d = n / Trilili.BASE;
                return new Question("Combien de dizaines trilili dans " + t(n) + " ?", d,
                        "<p>Le chiffre de gauche donne les dizaines : <b>" + t(n) + "</b> contient <b>" + t(d) + "</b> dizaine(s) et "
                                + t(n % Trilili.BASE) + " unité(s).</p>");
            }
            case 9: { // escalier
                int a = r(1, 4), b = a + r(2, 6);
                return new Question(t(a) + " \u25E2 " + t(b) + " = ?", Expr.stairs(a, b), Methods.stairs(a, b));
            }
            case 10: { int a = r(60, 900), b = r(2, 11); return op('*', a, b); }
            case 11: { int b = r(2, 11), q = r(6, 140); return op('/', (long) b * q, b); }
            case 12: { int a = r(200, 1700), b = r(50, a); return op('-', a, b); }
            case 13: { // théorème de trilili
                int n = r(13, 140);
                long sq = (long) n * n;
                String last = String.valueOf(Trilili.digit((int) (sq % Trilili.BASE)));
                return new Question("Par quel chiffre finit " + t(n) + "\u00B2 ? (sans tout calculer !)", sq % Trilili.BASE,
                        Methods.THEOREM + Methods.theoremNote(n) + "<p>Il suffit de regarder le dernier chiffre : " + t(n % Trilili.BASE) + " \u00D7 "
                                + t(n % Trilili.BASE) + " = " + t((long) (n % Trilili.BASE) * (n % Trilili.BASE)) + " → finit par <b>" + last + "</b>.</p>");
            }
            case 14: { int a = r(1, 9), b = a + r(8, 30); return new Question(t(a) + " \u25E2 " + t(b) + " = ?", Expr.stairs(a, b), Methods.stairs(a, b)); }
            default: { int a = r(12, 120), b = r(12, 60); return op('*', a, b); }
        }
    }

    private Question op(char o, long a, long b) {
        String sym = o == '+' ? "+" : o == '-' ? "−" : o == '*' ? "×" : "÷";
        double res = o == '+' ? a + b : o == '-' ? a - b : o == '*' ? a * b : (double) a / b;
        String html = o == '+' ? Methods.addition(a, b) : o == '-' ? Methods.subtraction(a, b)
                : o == '*' ? Methods.multiplication(a, b) : Methods.division(a, b);
        return new Question(t(a) + " " + sym + " " + t(b) + " = ?", res, html);
    }
}
