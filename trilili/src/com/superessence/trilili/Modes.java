package com.superessence.trilili;

import android.app.AlertDialog;
import android.app.Dialog;
import android.content.DialogInterface;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.WebView;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/** Modes de calcul façon Casio : STAT, EQN (équations), TABLE (tableau de valeurs), BASE-N. */
final class Modes {
    private Modes() {}

    private static final String T = Trilili.T, P = Trilili.P;
    private static final String M = String.valueOf(Trilili.MINUS);

    static void showModeMenu(final MainActivity act, final CalcPanel calc) {
        String[] items = {"1 : COMP — calcul", "2 : STAT — statistiques", "3 : EQN — équations", "4 : TABLE — tableau de valeurs f(X)", "5 : BASE-N — bases 2, 8, 10, 12, 16"};
        new AlertDialog.Builder(act, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("MODE")
                .setItems(items, new DialogInterface.OnClickListener() {
                    public void onClick(DialogInterface d, int w) {
                        if (w == 1) stat(act, calc);
                        else if (w == 2) eqnMenu(act, calc);
                        else if (w == 3) table(act, calc);
                        else if (w == 4) baseN(act);
                    }
                }).show();
    }

    // ================================================================== saisie

    /** Convertit un texte tapé (T = Ŧ, P = Ψ, sin(, sqrt(, pi, x…) en expression interne. */
    static String typed(String s) {
        String[][] words = {
                {"sin⁻¹(", Expr.F_ASIN + "("}, {"cos⁻¹(", Expr.F_ACOS + "("}, {"tan⁻¹(", Expr.F_ATAN + "("},
                {"(?i)asin\\(", Expr.F_ASIN + "("}, {"(?i)acos\\(", Expr.F_ACOS + "("}, {"(?i)atan\\(", Expr.F_ATAN + "("},
                {"(?i)sin\\(", Expr.F_SIN + "("}, {"(?i)cos\\(", Expr.F_COS + "("}, {"(?i)tan\\(", Expr.F_TAN + "("},
                {"(?i)log\\(", Expr.F_LOG + "("}, {"(?i)ln\\(", Expr.F_LN + "("}, {"(?i)abs\\(", Expr.F_ABS + "("},
                {"(?i)sqrt\\(", "√("}, {"(?i)pi", "π"},
        };
        for (String[] w : words) {
            if (w[0].startsWith("(?i)")) s = s.replaceAll(w[0], java.util.regex.Matcher.quoteReplacement(w[1]));
            else s = s.replace(w[0], w[1]);
        }
        StringBuilder sb = new StringBuilder();
        for (char c : s.toCharArray()) {
            if (c == 'T' || c == 't') sb.append(Trilili.TRILILI);
            else if (c == 'P' || c == 'p') sb.append(Trilili.PSILILI);
            else if (c == 'x') sb.append('X');
            else if (c == '*') sb.append('×');
            else if (c == '/') sb.append('÷');
            else if (c == '-') sb.append(Trilili.MINUS);
            else if (c == ',') sb.append('.');
            else if (c == 'e') sb.append(Expr.CONST_E);
            else if (c == 'E') sb.append("×10^");
            else if (c != ' ') sb.append(c);
        }
        return sb.toString();
    }

    private static double num(EditText e, CalcPanel calc) {
        String s = e.getText().toString().trim();
        if (s.length() == 0) return 0;
        return Expr.eval(typed(s), calc.env);
    }

    /** Champ de saisie trilili (T → Ŧ et P → Ψ remplacés pendant la frappe). */
    static EditText field(final MainActivity act, String hint, boolean multi) {
        final EditText e = new EditText(act);
        e.setHint(hint);
        e.setHintTextColor(0xFF5B5285);
        e.setTextColor(MainActivity.TEXT);
        e.setTextSize(18);
        e.setPadding(act.dp(10), act.dp(8), act.dp(10), act.dp(8));
        e.setBackground(act.rounded(MainActivity.PANEL, act.dp(10)));
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS | (multi ? InputType.TYPE_TEXT_FLAG_MULTI_LINE : 0));
        if (!multi) e.setSingleLine(true);
        e.addTextChangedListener(new TextWatcher() {
            boolean busy;
            public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            public void onTextChanged(CharSequence s, int a, int b, int c) {}
            public void afterTextChanged(Editable s) {
                if (busy) return;
                String t = s.toString();
                // seulement les T/P isolés (pas dans sin, sqrt, pi…)
                String r = t.replaceAll("(?<![A-Za-z])[Tt](?![A-Za-z(])", T).replaceAll("(?<![A-Za-z])[Pp](?![A-Za-z(])", P);
                if (!r.equals(t)) {
                    busy = true;
                    int sel = e.getSelectionStart();
                    e.setText(r);
                    e.setSelection(Math.min(sel, r.length()));
                    busy = false;
                }
            }
        });
        return e;
    }

    private static final class Screen {
        Dialog dialog;
        LinearLayout form;
        WebView out;
    }

    private static Screen screen(final MainActivity act, String title) {
        final Screen sc = new Screen();
        sc.dialog = new Dialog(act, android.R.style.Theme_Material_NoActionBar);
        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setBackgroundColor(MainActivity.BG);
        LinearLayout bar = new LinearLayout(act);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(act.dp(12), act.dp(10), act.dp(12), act.dp(6));
        TextView t = new TextView(act);
        t.setText(title);
        t.setTextSize(18);
        t.setTextColor(MainActivity.KEY_TRI);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        bar.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        bar.addView(act.pillButton("Fermer", MainActivity.KEY_FN, MainActivity.TEXT, new View.OnClickListener() {
            public void onClick(View v) { sc.dialog.dismiss(); }
        }));
        box.addView(bar);
        ScrollView sv = new ScrollView(act);
        LinearLayout inner = new LinearLayout(act);
        inner.setOrientation(LinearLayout.VERTICAL);
        inner.setPadding(act.dp(12), 0, act.dp(12), act.dp(12));
        sc.form = new LinearLayout(act);
        sc.form.setOrientation(LinearLayout.VERTICAL);
        inner.addView(sc.form);
        sc.out = act.newWebView();
        inner.addView(sc.out, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        sv.addView(inner);
        box.addView(sv, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        sc.dialog.setContentView(box);
        if (sc.dialog.getWindow() != null) {
            sc.dialog.getWindow().setStatusBarColor(MainActivity.BG);
            sc.dialog.getWindow().setNavigationBarColor(MainActivity.BG);
        }
        return sc;
    }

    private static void html(MainActivity act, Screen sc, String body) {
        act.loadPage(sc.out, Fiche.page(body));
    }

    private static TextView label(MainActivity act, String s) {
        TextView t = new TextView(act);
        t.setText(s);
        t.setTextColor(MainActivity.TEXT_DIM);
        t.setTextSize(13);
        t.setPadding(0, act.dp(8), 0, act.dp(3));
        return t;
    }

    private static String tv(double v) {
        return "<b class='gold'>" + Trilili.show(v) + "</b>" + frac(v) + " <span class='dim'>(" + Trilili.formatDecimal(v) + ")</span>";
    }

    private static String frac(double v) {
        String f = Trilili.fraction(v);
        return f != null && !Trilili.isExact(v) ? " = " + f : (f != null && Trilili.show(v).length() > 6 ? " = " + f : "");
    }

    private static String err(String msg) {
        return "<p style='color:#FF6B6B'><b>Math ERROR</b> : " + Methods.esc(msg == null ? "saisie invalide" : msg) + "</p>";
    }

    // ================================================================== EQN

    static void eqnMenu(final MainActivity act, final CalcPanel calc) {
        String[] items = {"aX² + bX + c = 0 (degré 2)", "aX³ + bX² + cX + d = 0 (degré 3)",
                "Système à 2 inconnues (X, Y)", "Système à 3 inconnues (X, Y, Z)"};
        new AlertDialog.Builder(act, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("EQN — équations")
                .setItems(items, new DialogInterface.OnClickListener() {
                    public void onClick(DialogInterface d, int w) {
                        if (w == 0) poly(act, calc, 2);
                        else if (w == 1) poly(act, calc, 3);
                        else system(act, calc, w == 2 ? 2 : 3);
                    }
                }).show();
    }

    private static void poly(final MainActivity act, final CalcPanel calc, final int deg) {
        final Screen sc = screen(act, deg == 2 ? "EQN · degré 2" : "EQN · degré 3");
        sc.form.addView(label(act, deg == 2 ? "aX² + bX + c = 0   (coefficients en trilili, T = " + T + ", P = " + P + ")"
                : "aX³ + bX² + cX + d = 0   (coefficients en trilili)"));
        final String[] names = deg == 2 ? new String[]{"a", "b", "c"} : new String[]{"a", "b", "c", "d"};
        final EditText[] f = new EditText[names.length];
        LinearLayout row = new LinearLayout(act);
        for (int i = 0; i < names.length; i++) {
            f[i] = field(act, names[i], false);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            lp.rightMargin = act.dp(4);
            row.addView(f[i], lp);
        }
        sc.form.addView(row);
        sc.form.addView(solveButton(act, new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    double[] c = new double[names.length];
                    for (int i = 0; i < c.length; i++) c[i] = num(f[i], calc);
                    html(act, sc, deg == 2 ? quadratic(c[0], c[1], c[2]) : cubic(c[0], c[1], c[2], c[3]));
                } catch (RuntimeException e) {
                    html(act, sc, err(e.getMessage()));
                }
            }
        }));
        html(act, sc, deg == 2 ? "<p class='hint'>Exemple : X² − 5X + 5 = 0 → a = 1, b = −5, c = 5. "
                + "Les solutions sont expliquées avec le discriminant Δ, en trilili.</p>"
                : "<p class='hint'>Exemple : X³ − 5X² + 9X − 5 = 0 (a = 1, b = −5, c = 9, d = −5).</p>");
        sc.dialog.show();
    }

    static String quadratic(double a, double b, double c) {
        if (a == 0) {
            if (b == 0) return err(c == 0 ? "tous les nombres sont solutions" : "aucune solution");
            return "<p>a = 0 : c'est une équation du 1er degré. bX + c = 0 donc X = −c ÷ b = " + tv(-c / b) + "</p>";
        }
        double d = b * b - 4 * a * c;
        StringBuilder sb = new StringBuilder("<h2>Solutions</h2>");
        String A = Trilili.show(a), B = Trilili.show(b), C = Trilili.show(c);
        if (d > 1e-14 * Math.max(1, b * b)) {
            double s = Math.sqrt(d), x1 = (-b + s) / (2 * a), x2 = (-b - s) / (2 * a);
            sb.append("<div class='card big'>X₁ = ").append(tv(x1)).append("<br>X₂ = ").append(tv(x2)).append("</div>");
        } else if (Math.abs(d) <= 1e-14 * Math.max(1, b * b)) {
            d = 0;
            sb.append("<div class='card big'>X = ").append(tv(-b / (2 * a))).append(" <span class='dim'>(solution double)</span></div>");
        } else {
            double re = -b / (2 * a), im = Math.sqrt(-d) / (2 * Math.abs(a));
            sb.append("<div class='card big'>X = ").append(Trilili.show(re)).append(" + ").append(Trilili.show(im)).append("<i>i</i><br>X = ")
                    .append(Trilili.show(re)).append(" − ").append(Trilili.show(im)).append("<i>i</i></div>")
                    .append("<p class='dim'>Pas de solution réelle : ce sont des nombres complexes (<i>i</i>² = −1).</p>");
        }
        sb.append("<h2>Méthode du discriminant</h2><ol>");
        sb.append("<li>Δ = b² − 4ac = (").append(B).append(")² − 4 × ").append(A).append(" × ").append(C)
                .append(" = ").append(Trilili.show(b * b)).append(" − ").append(Trilili.show(4 * a * c)).append(" = <b>").append(Trilili.show(d)).append("</b></li>");
        if (d > 0) {
            sb.append("<li>Δ > 0 : deux solutions. √Δ = ").append(Trilili.show(Math.sqrt(d))).append("</li>");
            sb.append("<li>X = (−b ± √Δ) ÷ 2a = (").append(Trilili.show(-b)).append(" ± ").append(Trilili.show(Math.sqrt(d)))
                    .append(") ÷ ").append(Trilili.show(2 * a)).append("</li>");
            double x1 = (-b + Math.sqrt(d)) / (2 * a), x2 = (-b - Math.sqrt(d)) / (2 * a);
            sb.append("<li>Vérification : X₁ + X₂ = ").append(Trilili.show(x1 + x2)).append(" = −b ÷ a ✔ et X₁ × X₂ = ")
                    .append(Trilili.show(x1 * x2)).append(" = c ÷ a ✔</li>");
        } else if (d == 0) {
            sb.append("<li>Δ = 0 : une seule solution, X = −b ÷ 2a = ").append(Trilili.show(-b)).append(" ÷ ").append(Trilili.show(2 * a)).append("</li>");
        } else {
            sb.append("<li>Δ < 0 : pas de racine carrée réelle. On écrit √Δ = √(").append(Trilili.show(-d)).append(") × <i>i</i></li>");
        }
        sb.append("</ol>");
        double xv = -b / (2 * a);
        sb.append("<p class='dim'>Sommet de la parabole : X = ").append(Trilili.show(xv)).append(", valeur ").append(Trilili.show(a * xv * xv + b * xv + c)).append("</p>");
        sb.append(plot(a, b, c, 0, 2));
        return sb.toString();
    }

    static String cubic(double a, double b, double c, double d) {
        if (a == 0) return quadratic(b, c, d);
        double p = (3 * a * c - b * b) / (3 * a * a), q = (2 * b * b * b - 9 * a * b * c + 27 * a * a * d) / (27 * a * a * a);
        double shift = -b / (3 * a), disc = q * q / 4 + p * p * p / 27;
        StringBuilder sb = new StringBuilder("<h2>Solutions</h2><div class='card big'>");
        List<Double> real = new ArrayList<Double>();
        if (disc > 1e-12) {
            double u = Math.cbrt(-q / 2 + Math.sqrt(disc)), v = Math.cbrt(-q / 2 - Math.sqrt(disc));
            double x1 = u + v + shift, re = -(u + v) / 2 + shift, im = Math.sqrt(3) / 2 * Math.abs(u - v);
            real.add(x1);
            sb.append("X₁ = ").append(tv(x1)).append("<br>X₂ = ").append(Trilili.show(re)).append(" + ").append(Trilili.show(im))
                    .append("<i>i</i><br>X₃ = ").append(Trilili.show(re)).append(" − ").append(Trilili.show(im)).append("<i>i</i>");
        } else {
            if (Math.abs(p) < 1e-12) {
                real.add(shift + Math.cbrt(-q));
            } else {
                double r = 2 * Math.sqrt(-p / 3), phi = Math.acos(Math.max(-1, Math.min(1, 3 * q / (p * r))));
                for (int k = 0; k < 3; k++) real.add(r * Math.cos((phi - 2 * Math.PI * k) / 3) + shift);
            }
            for (int i = 0; i < real.size(); i++) {
                double x = real.get(i);
                x = Math.abs(x - Math.rint(x)) < 1e-9 ? Math.rint(x) : x;
                real.set(i, x);
                sb.append(i > 0 ? "<br>" : "").append("X").append((char) ('₁' + i)).append(" = ").append(tv(x));
            }
        }
        sb.append("</div><h2>Méthode</h2><ol><li>On divise par a et on pose X = t + ").append(Trilili.show(shift))
                .append(" pour enlever le terme en X² : t³ + pt + q = 0 avec p = ").append(Trilili.show(p)).append(" et q = ").append(Trilili.show(q)).append(".</li>");
        sb.append("<li>On calcule (q ÷ 2)² + (p ÷ 3)³ = ").append(Trilili.show(disc)).append(disc > 1e-12 ? " > 0 : une solution réelle et deux complexes (formule de Cardan)."
                : " ≤ 0 : trois solutions réelles (méthode trigonométrique).").append("</li>");
        sb.append("<li>Vérification : ");
        for (double x : real) sb.append("f(").append(Trilili.show(x)).append(") = ").append(Trilili.show(Math.abs(((a * x + b) * x + c) * x + d) < 1e-9 ? 0 : ((a * x + b) * x + c) * x + d)).append(" ✔ ");
        sb.append("</li></ol>");
        return sb.toString();
    }

    private static void system(final MainActivity act, final CalcPanel calc, final int n) {
        final Screen sc = screen(act, "EQN · système " + n + " inconnues");
        sc.form.addView(label(act, n == 2 ? "aX + bY = c   (une ligne par équation)" : "aX + bY + cZ = d"));
        final EditText[][] f = new EditText[n][n + 1];
        String[] heads = n == 2 ? new String[]{"a", "b", "c"} : new String[]{"a", "b", "c", "d"};
        for (int i = 0; i < n; i++) {
            LinearLayout row = new LinearLayout(act);
            row.setPadding(0, 0, 0, act.dp(4));
            for (int j = 0; j <= n; j++) {
                f[i][j] = field(act, heads[j] + (i + 1), false);
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
                lp.rightMargin = act.dp(4);
                row.addView(f[i][j], lp);
            }
            sc.form.addView(row);
        }
        sc.form.addView(solveButton(act, new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    double[][] m = new double[n][n + 1];
                    for (int i = 0; i < n; i++) for (int j = 0; j <= n; j++) m[i][j] = num(f[i][j], calc);
                    html(act, sc, cramer(m));
                } catch (RuntimeException e) {
                    html(act, sc, err(e.getMessage()));
                }
            }
        }));
        html(act, sc, n == 2 ? "<p class='hint'>Exemple : X + Y = 10 et X \u2212 Y = 2 → a\u2081 = 1, b\u2081 = 1, c\u2081 = 10 ; a\u2082 = 1, b\u2082 = \u22121, c\u2082 = 2. "
                + "Réponse : X = " + Trilili.toBase(7) + ", Y = " + Trilili.toBase(5) + ".</p>"
                : "<p class='hint'>Une ligne par équation : a, b, c devant X, Y, Z, puis d après le signe =.</p>");
        sc.dialog.show();
    }

    static double det(double[][] m, int n) {
        if (n == 2) return m[0][0] * m[1][1] - m[0][1] * m[1][0];
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    }

    static String cramer(double[][] m) {
        int n = m.length;
        double[][] a = new double[n][n];
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) a[i][j] = m[i][j];
        double D = det(a, n);
        String vars = "XYZ";
        if (Math.abs(D) < 1e-12) return err("le déterminant vaut 0 : pas de solution unique (droites parallèles ou confondues)");
        StringBuilder sol = new StringBuilder("<h2>Solutions</h2><div class='card big'>");
        StringBuilder ex = new StringBuilder("<h2>Méthode de Cramer</h2><ol><li>Déterminant du système : D = <b>").append(Trilili.show(D)).append("</b> (non nul ✔)</li>");
        for (int k = 0; k < n; k++) {
            double[][] b = new double[n][n];
            for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) b[i][j] = j == k ? m[i][n] : m[i][j];
            double Dk = det(b, n), x = Dk / D;
            if (Math.abs(x - Math.rint(x)) < 1e-10) x = Math.rint(x);
            sol.append(k > 0 ? "<br>" : "").append(vars.charAt(k)).append(" = ").append(tv(x));
            ex.append("<li>On remplace la colonne de ").append(vars.charAt(k)).append(" par les seconds membres : D").append(vars.charAt(k)).append(" = ")
                    .append(Trilili.show(Dk)).append(", donc ").append(vars.charAt(k)).append(" = D").append(vars.charAt(k)).append(" ÷ D = ")
                    .append(Trilili.show(Dk)).append(" ÷ ").append(Trilili.show(D)).append(" = <b>").append(Trilili.show(x)).append("</b></li>");
        }
        ex.append("</ol><p class='dim'>Pour 2 inconnues : D = a₁b₂ − a₂b₁.</p>");
        return sol.append("</div>").toString() + ex;
    }

    private static View solveButton(MainActivity act, View.OnClickListener l) {
        LinearLayout row = new LinearLayout(act);
        row.setPadding(0, act.dp(10), 0, act.dp(4));
        row.addView(act.pillButton("Résoudre  =", MainActivity.KEY_OP, MainActivity.TEXT, l));
        return row;
    }

    // ================================================================== TABLE

    static void table(final MainActivity act, final CalcPanel calc) {
        final Screen sc = screen(act, "TABLE · f(X)");
        sc.form.addView(label(act, "f(X) =   (T = " + T + ", P = " + P + ", x = X, ^ puissance, sin( cos( sqrt( …)"));
        final EditText fx = field(act, "ex. X^2 − 3X + 1", false);
        fx.setTypeface(Typeface.MONOSPACE);
        sc.form.addView(fx);
        String[] quick = {"X", T, P, "^", "²", "√(", "sin(", "cos(", "(", ")", "+", "−", "×", "÷", "◢"};
        HorizontalScrollView hs = new HorizontalScrollView(act);
        LinearLayout q = new LinearLayout(act);
        q.setPadding(0, act.dp(6), 0, 0);
        for (final String s : quick) {
            TextView b = act.pillButton(s, MainActivity.KEY_NUM, MainActivity.TEXT, new View.OnClickListener() {
                public void onClick(View v) {
                    int p = Math.max(0, fx.getSelectionStart());
                    fx.getText().insert(p, s);
                }
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = act.dp(4);
            q.addView(b, lp);
        }
        hs.addView(q);
        sc.form.addView(hs);
        LinearLayout row = new LinearLayout(act);
        final EditText start = field(act, "début", false), end = field(act, "fin", false), step = field(act, "pas", false);
        start.setText("0");
        end.setText("10");
        step.setText("1");
        for (EditText e : new EditText[]{start, end, step}) {
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            lp.rightMargin = act.dp(4);
            lp.topMargin = act.dp(8);
            row.addView(e, lp);
        }
        sc.form.addView(row);
        sc.form.addView(solveButton(act, new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    String f = typed(fx.getText().toString());
                    if (f.length() == 0) throw new IllegalArgumentException("écris une fonction f(X)");
                    double a = num(start, calc), b = num(end, calc), s = num(step, calc);
                    if (s <= 0) throw new IllegalArgumentException("le pas doit être positif");
                    int n = (int) Math.floor((b - a) / s + 1e-9) + 1;
                    if (n < 1 || n > 145) throw new IllegalArgumentException("entre 1 et 101 lignes (101 = cent quarante-cinq)");
                    html(act, sc, tableHtml(f, fx.getText().toString(), a, s, n, calc.env));
                } catch (RuntimeException e) {
                    html(act, sc, err(e.getMessage()));
                }
            }
        }));
        html(act, sc, "<p class='hint'>Écris une fonction de X, choisis le début, la fin et le pas (en trilili), puis touche Résoudre : "
                + "tu obtiens le tableau de valeurs et la courbe.</p>");
        sc.dialog.show();
    }

    static String tableHtml(String f, String shown, double a, double s, int n, Expr.Env base) {
        double[] xs = new double[n], ys = new double[n];
        boolean[] ok = new boolean[n];
        StringBuilder sb = new StringBuilder("<div class='card'>f(X) = ").append(Methods.esc(shown)).append("</div><table class='conv'><tr><th>X</th><th>f(X)</th><th class='dim'>décimal</th></tr>");
        for (int i = 0; i < n; i++) {
            double x = a + i * s;
            if (Math.abs(x - Math.rint(x)) < 1e-10) x = Math.rint(x);
            xs[i] = x;
            Expr.Env e = new Expr.Env(base.ans);
            System.arraycopy(base.vars, 0, e.vars, 0, base.vars.length);
            e.angle = base.angle;
            e.vars[Expr.VARS.indexOf('X')] = x;
            String y, yd;
            try {
                ys[i] = Expr.eval(f, e);
                ok[i] = true;
                y = Trilili.show(ys[i]);
                yd = Trilili.formatDecimal(ys[i]);
            } catch (RuntimeException ex) {
                y = "ERROR";
                yd = "";
            }
            sb.append("<tr><td>").append(Trilili.show(x)).append("</td><td class='gold'>").append(y).append("</td><td class='dim'>").append(yd).append("</td></tr>");
        }
        sb.append("</table>");
        return svgPlot(xs, ys, ok, true) + sb;
    }

    /** Courbe SVG simple. */
    static String svgPlot(double[] xs, double[] ys, boolean[] ok, boolean line) {
        double minX = Double.MAX_VALUE, maxX = -Double.MAX_VALUE, minY = Double.MAX_VALUE, maxY = -Double.MAX_VALUE;
        int count = 0;
        for (int i = 0; i < xs.length; i++) {
            if (!ok[i]) continue;
            count++;
            minX = Math.min(minX, xs[i]); maxX = Math.max(maxX, xs[i]);
            minY = Math.min(minY, ys[i]); maxY = Math.max(maxY, ys[i]);
        }
        if (count < 2) return "";
        if (maxY - minY < 1e-12) { maxY += 1; minY -= 1; }
        if (maxX - minX < 1e-12) { maxX += 1; minX -= 1; }
        double W = 340, H = 190, pad = 22;
        StringBuilder sb = new StringBuilder("<svg viewBox='0 0 340 190' style='width:100%;background:#1A1530;border-radius:12px;margin:8px 0'>");
        // axes
        if (minY <= 0 && maxY >= 0) {
            double y0 = H - pad - (0 - minY) / (maxY - minY) * (H - 2 * pad);
            sb.append(String.format(Locale.US, "<line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='#5b5285' stroke-width='1'/>", pad, y0, W - pad, y0));
        }
        if (minX <= 0 && maxX >= 0) {
            double x0 = pad + (0 - minX) / (maxX - minX) * (W - 2 * pad);
            sb.append(String.format(Locale.US, "<line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='#5b5285' stroke-width='1'/>", x0, pad, x0, H - pad));
        }
        StringBuilder pts = new StringBuilder();
        for (int i = 0; i < xs.length; i++) {
            if (!ok[i]) continue;
            double px = pad + (xs[i] - minX) / (maxX - minX) * (W - 2 * pad);
            double py = H - pad - (ys[i] - minY) / (maxY - minY) * (H - 2 * pad);
            pts.append(String.format(Locale.US, "%.1f,%.1f ", px, py));
            sb.append(String.format(Locale.US, "<circle cx='%.1f' cy='%.1f' r='2.5' fill='#E3B341'/>", px, py));
        }
        if (line) sb.append("<polyline fill='none' stroke='#B9A6FF' stroke-width='2' points='").append(pts).append("'/>");
        sb.append("<text x='6' y='14' fill='#9C93C4' font-size='10'>").append(Trilili.show(maxY)).append("</text>");
        sb.append("<text x='6' y='184' fill='#9C93C4' font-size='10'>").append(Trilili.show(minY)).append("</text>");
        sb.append("<text x='300' y='184' fill='#9C93C4' font-size='10'>X=").append(Trilili.show(maxX)).append("</text>");
        return sb.append("</svg>").toString();
    }

    private static String plot(double a, double b, double c, int unused, int unused2) {
        double xv = -b / (2 * a), span = Math.max(3, Math.abs(xv) + 3);
        int n = 41;
        double[] xs = new double[n], ys = new double[n];
        boolean[] ok = new boolean[n];
        for (int i = 0; i < n; i++) {
            xs[i] = xv - span + 2 * span * i / (n - 1);
            ys[i] = a * xs[i] * xs[i] + b * xs[i] + c;
            ok[i] = true;
        }
        return svgPlot(xs, ys, ok, true);
    }

    // ================================================================== STAT

    static void stat(final MainActivity act, final CalcPanel calc) {
        final Screen sc = screen(act, "STAT");
        sc.form.addView(label(act, "1 variable : valeurs séparées par des espaces.   2 variables : une paire « x y » par ligne.   (en trilili, T = " + T + ", P = " + P + ")"));
        final EditText data = field(act, "ex. 4 5 7 T 9 10 10", true);
        data.setMinLines(4);
        data.setGravity(Gravity.TOP);
        sc.form.addView(data);
        LinearLayout row = new LinearLayout(act);
        row.setPadding(0, act.dp(10), 0, act.dp(4));
        TextView one = act.pillButton("1 variable", MainActivity.KEY_OP, MainActivity.TEXT, new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    html(act, sc, stat1(parseList(data.getText().toString(), calc)));
                } catch (RuntimeException e) {
                    html(act, sc, err(e.getMessage()));
                }
            }
        });
        TextView two = act.pillButton("2 variables (régression)", MainActivity.KEY_FN, MainActivity.TEXT, new View.OnClickListener() {
            public void onClick(View v) {
                try {
                    html(act, sc, stat2(data.getText().toString(), calc));
                } catch (RuntimeException e) {
                    html(act, sc, err(e.getMessage()));
                }
            }
        });
        row.addView(one);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = act.dp(8);
        row.addView(two, lp);
        sc.form.addView(row);
        html(act, sc, "<p class='hint'>Moyenne, écart-type, médiane, quartiles, mode… tout est calculé et affiché en trilili. "
                + "Avec deux variables : droite de régression y = a + bX, coefficient de corrélation r et nuage de points.</p>");
        sc.dialog.show();
    }

    static double[] parseList(String s, CalcPanel calc) {
        String[] parts = s.trim().split("[\\s;]+");
        List<Double> v = new ArrayList<Double>();
        for (String p : parts) if (p.length() > 0) v.add(Expr.eval(typed(p), calc.env));
        if (v.isEmpty()) throw new IllegalArgumentException("aucune valeur");
        double[] a = new double[v.size()];
        for (int i = 0; i < a.length; i++) a[i] = v.get(i);
        return a;
    }

    private static double median(double[] s, int from, int to) { // [from, to)
        int n = to - from;
        if (n <= 0) return Double.NaN;
        return n % 2 == 1 ? s[from + n / 2] : (s[from + n / 2 - 1] + s[from + n / 2]) / 2;
    }

    static String stat1(double[] x) {
        int n = x.length;
        double sum = 0, sum2 = 0;
        for (double v : x) { sum += v; sum2 += v * v; }
        double mean = sum / n, var = Math.max(0, sum2 / n - mean * mean);
        double[] s = x.clone();
        Arrays.sort(s);
        double med = median(s, 0, n), q1 = median(s, 0, n / 2), q3 = median(s, (n + 1) / 2, n);
        // mode
        double mode = s[0];
        int best = 0;
        for (int i = 0; i < n; ) {
            int j = i;
            while (j < n && s[j] == s[i]) j++;
            if (j - i > best) { best = j - i; mode = s[i]; }
            i = j;
        }
        StringBuilder sb = new StringBuilder("<h2>Résultats (1 variable)</h2><table class='conv'>");
        row(sb, "n (effectif)", n);
        row(sb, "Σx", sum);
        row(sb, "Σx²", sum2);
        row(sb, "x̄ (moyenne)", mean);
        row(sb, "σx (écart-type)", Math.sqrt(var));
        if (n > 1) row(sb, "sx (écart-type échantillon)", Math.sqrt(var * n / (n - 1)));
        row(sb, "min", s[0]);
        if (n > 1) row(sb, "Q1", q1);
        row(sb, "Méd (médiane)", med);
        if (n > 1) row(sb, "Q3", q3);
        row(sb, "max", s[n - 1]);
        sb.append("<tr><td>mode</td><td class='gold'>").append(Trilili.show(mode)).append("</td><td class='dim'>").append(Trilili.toBase(best)).append(" fois</td></tr>");
        sb.append("</table><h3>Comment on trouve la moyenne</h3><p class='hint'>On additionne toutes les valeurs (Σx = ").append(Trilili.show(sum))
                .append(") puis on divise par l'effectif (").append(Trilili.toBase(n)).append(") : x̄ = ").append(Trilili.show(sum)).append(" ÷ ")
                .append(Trilili.toBase(n)).append(" = <b>").append(Trilili.show(mean)).append("</b>.</p><p class='hint'>Valeurs rangées : ");
        for (int i = 0; i < n && i < 60; i++) sb.append(i > 0 ? " · " : "").append(Trilili.show(s[i]));
        return sb.append("</p>").toString();
    }

    private static void row(StringBuilder sb, String name, double v) {
        sb.append("<tr><td>").append(name).append("</td><td class='gold'>").append(Trilili.show(v)).append("</td><td class='dim'>").append(Trilili.formatDecimal(v)).append("</td></tr>");
    }

    static String stat2(String text, CalcPanel calc) {
        List<double[]> pts = new ArrayList<double[]>();
        for (String line : text.split("\n")) {
            String[] p = line.trim().split("[\\s;]+");
            if (p.length == 1 && p[0].length() == 0) continue;
            if (p.length != 2) throw new IllegalArgumentException("chaque ligne doit contenir deux nombres : x y");
            pts.add(new double[]{Expr.eval(typed(p[0]), calc.env), Expr.eval(typed(p[1]), calc.env)});
        }
        int n = pts.size();
        if (n < 2) throw new IllegalArgumentException("il faut au moins deux points");
        double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
        for (double[] p : pts) { sx += p[0]; sy += p[1]; sxx += p[0] * p[0]; syy += p[1] * p[1]; sxy += p[0] * p[1]; }
        double den = n * sxx - sx * sx;
        if (Math.abs(den) < 1e-12) throw new IllegalArgumentException("toutes les valeurs de x sont égales");
        double b = (n * sxy - sx * sy) / den, a = (sy - b * sx) / n;
        double rden = Math.sqrt(den * (n * syy - sy * sy));
        double r = rden == 0 ? 1 : (n * sxy - sx * sy) / rden;
        StringBuilder sb = new StringBuilder("<h2>Régression linéaire</h2><div class='card big'>y = ").append(Trilili.show(a)).append(" + ").append(Trilili.show(b)).append("X</div><table class='conv'>");
        row(sb, "n", n);
        row(sb, "x̄", sx / n);
        row(sb, "ȳ", sy / n);
        row(sb, "a (ordonnée à l'origine)", a);
        row(sb, "b (pente)", b);
        row(sb, "r (corrélation)", r);
        row(sb, "Σx", sx);
        row(sb, "Σy", sy);
        row(sb, "Σxy", sxy);
        sb.append("</table><p class='hint'>r proche de 1 ou de −1 : les points sont presque alignés. b est la pente : y augmente de b quand x augmente de 1.</p>");
        double[] xs = new double[n], ys = new double[n];
        boolean[] ok = new boolean[n];
        for (int i = 0; i < n; i++) { xs[i] = pts.get(i)[0]; ys[i] = pts.get(i)[1]; ok[i] = true; }
        return svgPlot(xs, ys, ok, false) + sb;
    }

    // ================================================================== BASE-N

    static void baseN(final MainActivity act) {
        final Screen sc = screen(act, "BASE-N");
        sc.form.addView(label(act, "Nombre entier, et sa base d'écriture :"));
        final EditText in = field(act, "ex. 2" + T + "4", false);
        sc.form.addView(in);
        final int[] base = {12};
        final int[] bases = {12, 10, 2, 8, 16};
        final String[] names = {"TRI (12)", "DEC", "BIN", "OCT", "HEX"};
        LinearLayout row = new LinearLayout(act);
        row.setPadding(0, act.dp(8), 0, act.dp(4));
        final TextView[] btns = new TextView[bases.length];
        final Runnable update = new Runnable() {
            public void run() {
                for (int i = 0; i < bases.length; i++)
                    btns[i].setBackground(act.rounded(bases[i] == base[0] ? MainActivity.KEY_OP : MainActivity.KEY_NUM, act.dp(14)));
                String s = in.getText().toString().trim().toUpperCase(Locale.ROOT);
                if (s.length() == 0) { html(act, sc, "<p class='hint'>Choisis la base dans laquelle tu écris, puis tape le nombre.</p>"); return; }
                try {
                    boolean neg = s.startsWith("-") || s.startsWith(M);
                    if (neg) s = s.substring(1);
                    long v;
                    if (base[0] == 12) v = (long) Trilili.parse(s.replace('P', Trilili.PSILILI));
                    else v = Long.parseLong(s, base[0]);
                    if (neg) v = -v;
                    StringBuilder sb = new StringBuilder("<table class='conv'><tr><th>base</th><th>écriture</th></tr>");
                    sb.append("<tr><td>trilili (12)</td><td class='gold'>").append(Trilili.toBase(v)).append("</td></tr>");
                    sb.append("<tr><td>décimal (10)</td><td>").append(v).append("</td></tr>");
                    sb.append("<tr><td>binaire (2)</td><td>").append(Long.toString(v, 2)).append("</td></tr>");
                    sb.append("<tr><td>octal (8)</td><td>").append(Long.toString(v, 8)).append("</td></tr>");
                    sb.append("<tr><td>hexadécimal (16)</td><td>").append(Long.toString(v, 16).toUpperCase(Locale.ROOT)).append("</td></tr></table>");
                    sb.append("<p class='dim'>Le trilili est une base 12 avec des chiffres à lui (").append(T).append(" et ").append(P)
                            .append(") : l'hexadécimal, lui, utilise les lettres A à F après 9.</p>");
                    if (v >= 0 && v < 1e12) sb.append(Methods.decToTri(v));
                    html(act, sc, sb.toString());
                } catch (RuntimeException e) {
                    html(act, sc, err("chiffre invalide pour cette base"));
                }
            }
        };
        for (int i = 0; i < bases.length; i++) {
            final int b = bases[i];
            btns[i] = act.pillButton(names[i], MainActivity.KEY_NUM, MainActivity.TEXT, new View.OnClickListener() {
                public void onClick(View v) { base[0] = b; update.run(); }
            });
            btns[i].setTextSize(12);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            lp.rightMargin = act.dp(4);
            row.addView(btns[i], lp);
        }
        sc.form.addView(row);
        in.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            public void onTextChanged(CharSequence s, int a, int b, int c) {}
            public void afterTextChanged(Editable s) { update.run(); }
        });
        update.run();
        sc.dialog.show();
    }
}
