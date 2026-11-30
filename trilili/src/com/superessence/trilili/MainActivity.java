package com.superessence.trilili;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

public class MainActivity extends Activity {

    static final int BG = 0xFF0E0B1A;
    static final int PANEL = 0xFF1A1530;
    static final int KEY_NUM = 0xFF262040;
    static final int KEY_FN = 0xFF332A55;
    static final int KEY_OP = 0xFF6C4BF4;
    static final int KEY_EQ = 0xFFFF7A59;
    static final int KEY_TRI = 0xFFE3B341;
    static final int KEY_PSI = 0xFF5EEAD4;
    static final int KEY_STAIRS = 0xFFB04BF4;
    static final int TEXT = 0xFFF2EEFF;
    static final int TEXT_DIM = 0xFF9C93C4;
    static final int GOOD = 0xFF4ADE80;
    static final int BAD = 0xFFFF6B6B;

    private final String T = Trilili.T;
    private final String P = Trilili.P;
    private final String ST = String.valueOf(Expr.STAIRS);
    private static final String MINUS = String.valueOf(Trilili.MINUS);

    private FrameLayout content;
    private final View[] pages = new View[4];
    private final TextView[] tabs = new TextView[4];
    private int currentTab = 0;

    // calculatrice
    private TextView exprView, resultView, decimalView;
    private HorizontalScrollView exprScroll;
    private final StringBuilder expr = new StringBuilder();
    private double ans = 0;
    private boolean justEvaluated = false;
    private String lastExpr = null;
    private boolean showDecimal = true;
    private final List<String> history = new ArrayList<String>();

    // exercices
    private Quiz quiz;
    private Quiz.Question question;
    private int level = 0, score = 0, total = 0, streak = 0, best = 0;
    private boolean answered = false;
    private final StringBuilder answer = new StringBuilder();
    private TextView qText, qAnswer, qFeedback, qScore;
    private TextView[] levelButtons = new TextView[3];
    private View qExplainBtn;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        loadPrefs();
        quiz = new Quiz(System.nanoTime());
        if (savedInstanceState != null) {
            expr.append(savedInstanceState.getString("expr", ""));
            currentTab = savedInstanceState.getInt("tab", 0);
        }
        setContentView(buildRoot());
        selectTab(currentTab);
        refresh();
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putString("expr", expr.toString());
        out.putInt("tab", currentTab);
    }

    @Override
    public void onBackPressed() {
        if (currentTab != 0) selectTab(0);
        else super.onBackPressed();
    }

    // ================================================================== outils UI

    int dp(float v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics());
    }

    GradientDrawable rounded(int color, float radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(radius);
        return g;
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private TextView pill(String label, int bg, int fg, View.OnClickListener l) {
        TextView b = new TextView(this);
        b.setText(label);
        b.setTextColor(fg);
        b.setTextSize(14);
        b.setGravity(Gravity.CENTER);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        b.setPadding(dp(14), dp(9), dp(14), dp(9));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x44FFFFFF), rounded(bg, dp(18)), null));
        b.setOnClickListener(l);
        return b;
    }

    private TextView label(String s, float size, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        return t;
    }

    private WebView webView() {
        WebView w = new WebView(this);
        w.setBackgroundColor(BG);
        w.getSettings().setJavaScriptEnabled(true);
        w.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, String url) {
                int h = url.indexOf('#');
                if (h >= 0) {
                    String id = url.substring(h + 1).replaceAll("[^a-zA-Z0-9_-]", "");
                    view.evaluateJavascript("var e=document.getElementById('" + id + "');if(e)e.scrollIntoView();", null);
                }
                return true;
            }
        });
        return w;
    }

    private void loadHtml(WebView w, String body) {
        w.loadDataWithBaseURL("file:///android_asset/", body, "text/html", "utf-8", null);
    }

    /** Fenêtre plein écran avec une explication HTML. */
    void showHtml(String title, String bodyHtml) {
        final Dialog d = new Dialog(this, android.R.style.Theme_Material_NoActionBar);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setBackgroundColor(BG);
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(12), dp(10), dp(12), dp(6));
        TextView t = label(title, 18, KEY_TRI);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        bar.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        bar.addView(pill("Fermer", KEY_FN, TEXT, new View.OnClickListener() {
            public void onClick(View v) { d.dismiss(); }
        }));
        box.addView(bar);
        WebView w = webView();
        loadHtml(w, Fiche.page(bodyHtml));
        box.addView(w, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        d.setContentView(box);
        if (d.getWindow() != null) {
            d.getWindow().setStatusBarColor(BG);
            d.getWindow().setNavigationBarColor(BG);
        }
        d.show();
    }

    // ================================================================== racine + onglets

    private View buildRoot() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(BG);
        content = new FrameLayout(this);
        root.addView(content, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        pages[0] = buildCalculator();
        pages[1] = buildFiche();
        pages[2] = buildQuiz();
        pages[3] = buildConverter();
        for (View p : pages) {
            p.setVisibility(View.GONE);
            content.addView(p, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setBackgroundColor(PANEL);
        bar.setPadding(dp(6), dp(4), dp(6), dp(4));
        String[] names = {"Calcul", "Fiche", "Exercices", "Convertir"};
        String[] icons = {"±", "≡", "★", "⇄"};
        for (int i = 0; i < 4; i++) {
            final int idx = i;
            TextView tab = new TextView(this);
            tab.setText(icons[i] + "\n" + names[i]);
            tab.setGravity(Gravity.CENTER);
            tab.setTextSize(12);
            tab.setPadding(0, dp(6), 0, dp(6));
            tab.setBackground(new RippleDrawable(ColorStateList.valueOf(0x33FFFFFF), null, rounded(Color.WHITE, dp(14))));
            tab.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) { selectTab(idx); }
            });
            tabs[i] = tab;
            bar.addView(tab, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        }
        root.addView(bar, matchWrap());
        return root;
    }

    private void selectTab(int i) {
        currentTab = i;
        for (int k = 0; k < 4; k++) {
            pages[k].setVisibility(k == i ? View.VISIBLE : View.GONE);
            tabs[k].setTextColor(k == i ? KEY_TRI : TEXT_DIM);
            tabs[k].setTypeface(Typeface.create("sans-serif-medium", k == i ? Typeface.BOLD : Typeface.NORMAL));
        }
        if (i == 2 && question == null) nextQuestion();
    }

    // ================================================================== CALCULATRICE

    private View buildCalculator() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(12), dp(10), dp(12), dp(6));

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = label("TRILILI CALC", 15, KEY_TRI);
        title.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        title.setLetterSpacing(0.15f);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView hist = pill("Historique", KEY_NUM, TEXT_DIM, new View.OnClickListener() {
            public void onClick(View v) { showHistory(); }
        });
        hist.setTextSize(12);
        TextView th = pill("Théorème", KEY_NUM, KEY_TRI, new View.OnClickListener() {
            public void onClick(View v) { showHtml("Théorème de trilili", Methods.theoremProof()); }
        });
        th.setTextSize(12);
        LinearLayout.LayoutParams lpTh = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lpTh.rightMargin = dp(6);
        header.addView(th, lpTh);
        header.addView(hist);
        root.addView(header);

        LinearLayout screen = new LinearLayout(this);
        screen.setOrientation(LinearLayout.VERTICAL);
        screen.setGravity(Gravity.BOTTOM | Gravity.END);
        screen.setPadding(dp(18), dp(12), dp(18), dp(12));
        screen.setBackground(rounded(PANEL, dp(24)));

        exprScroll = new HorizontalScrollView(this);
        exprScroll.setHorizontalScrollBarEnabled(false);
        exprView = label("0", 36, TEXT);
        exprView.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        exprView.setSingleLine(true);
        exprScroll.addView(exprView);
        LinearLayout.LayoutParams lpScroll = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lpScroll.gravity = Gravity.END;
        screen.addView(exprScroll, lpScroll);

        resultView = label("", 26, KEY_TRI);
        resultView.setGravity(Gravity.END);
        resultView.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        screen.addView(resultView, matchWrap());

        decimalView = label("", 13, TEXT_DIM);
        decimalView.setGravity(Gravity.END);
        decimalView.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                showDecimal = !showDecimal;
                prefs().edit().putBoolean("dec", showDecimal).apply();
                Toast.makeText(MainActivity.this, showDecimal ? "Équivalent décimal affiché" : "Équivalent décimal masqué : 100 % trilili", Toast.LENGTH_SHORT).show();
                refresh();
            }
        });
        screen.addView(decimalView, matchWrap());

        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.END);
        actions.setPadding(0, dp(6), 0, 0);
        TextView explainBtn = pill("📖 Explication", KEY_FN, KEY_TRI, new View.OnClickListener() {
            public void onClick(View v) { explainCurrent(); }
        });
        explainBtn.setTextSize(13);
        actions.addView(explainBtn);
        screen.addView(actions, matchWrap());

        LinearLayout.LayoutParams lpScreen = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        lpScreen.topMargin = dp(8);
        lpScreen.bottomMargin = dp(8);
        root.addView(screen, lpScreen);

        // Chiffres dans l'ordre 0 1 2 3 4 Ŧ 5 6 7 Ψ 8 9 (lecture de bas en haut)
        String[][] rows = {
                {"C", "(", ")", "⌫", "÷"},
                {"√", "x²", "^", "x!", "×"},
                {P, "8", "9", "%", MINUS},
                {"5", "6", "7", "π", "+"},
                {"3", "4", T, ST, "Rép"},
                {"0", "1", "2", ".", "="},
        };
        LinearLayout pad = new LinearLayout(this);
        pad.setOrientation(LinearLayout.VERTICAL);
        for (String[] row : rows) {
            LinearLayout r = new LinearLayout(this);
            for (String k : row) r.addView(calcKey(k), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
            pad.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        }
        root.addView(pad, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 2.5f));
        return root;
    }

    private View key(String label, int color, int textColor, float textSize, String sub, View.OnClickListener click) {
        FrameLayout box = new FrameLayout(this);
        box.setPadding(dp(3), dp(3), dp(3), dp(3));
        LinearLayout btn = new LinearLayout(this);
        btn.setOrientation(LinearLayout.VERTICAL);
        btn.setGravity(Gravity.CENTER);
        btn.setBackground(new RippleDrawable(ColorStateList.valueOf(0x55FFFFFF), rounded(color, dp(20)), null));
        btn.setClickable(true);
        TextView t = label(label, textSize, textColor);
        t.setGravity(Gravity.CENTER);
        t.setIncludeFontPadding(false);
        btn.addView(t);
        if (sub != null) {
            TextView s = label(sub, 9, textColor == TEXT ? 0xCCF2EEFF : 0xFF2A2A10);
            s.setGravity(Gravity.CENTER);
            btn.addView(s);
        }
        btn.setOnClickListener(click);
        box.addView(btn, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        return box;
    }

    private View calcKey(final String k) {
        int color, textColor = TEXT;
        if (k.equals("=")) color = KEY_EQ;
        else if (k.equals(T)) { color = KEY_TRI; textColor = 0xFF1A1200; }
        else if (k.equals(P)) { color = KEY_PSI; textColor = 0xFF042A26; }
        else if (k.equals(ST)) color = KEY_STAIRS;
        else if ("+−×÷".contains(k)) color = KEY_OP;
        else if (k.length() == 1 && (Trilili.isDigit(k.charAt(0)) || k.equals("."))) color = KEY_NUM;
        else color = KEY_FN;
        boolean digit = color == KEY_NUM || k.equals(T) || k.equals(P);
        String sub = k.equals(T) ? "trilili" : k.equals(P) ? "psilili" : k.equals(ST) ? "escalier" : null;
        View v = key(k, color, textColor, digit ? 26 : 19, sub, new View.OnClickListener() {
            public void onClick(View v) {
                v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                onKey(k);
            }
        });
        View btn = ((FrameLayout) v).getChildAt(0);
        if (k.equals("⌫")) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View x) { onKey("C"); return true; }
            });
        } else if (k.equals(T)) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View x) {
                    Toast.makeText(MainActivity.this, T + " = trilili, le chiffre entre 4 et 5 (4 + 1 = " + T + ")", Toast.LENGTH_SHORT).show();
                    return true;
                }
            });
        } else if (k.equals(P)) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View x) {
                    Toast.makeText(MainActivity.this, P + " = psilili, le chiffre entre 7 et 8 (7 + 1 = " + P + ")", Toast.LENGTH_SHORT).show();
                    return true;
                }
            });
        } else if (k.equals(ST)) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View x) {
                    Toast.makeText(MainActivity.this, "a " + ST + " b = a + (a+1) + … + b   ex. 1 " + ST + " 4 = " + Trilili.show(10), Toast.LENGTH_LONG).show();
                    return true;
                }
            });
        }
        return v;
    }

    private boolean endsWithOperand() {
        if (expr.length() == 0) return false;
        char c = expr.charAt(expr.length() - 1);
        return Trilili.isDigit(c) || c == ')' || c == 'π' || c == '²' || c == '%' || c == '!' || c == 'p' || c == '…';
    }

    private static boolean isBinaryOp(char c) {
        return "+−×÷^◢".indexOf(c) >= 0;
    }

    private void onKey(String k) {
        boolean wasEval = justEvaluated;
        justEvaluated = false;
        if (k.equals("C")) {
            expr.setLength(0);
        } else if (k.equals("⌫")) {
            if (wasEval) expr.setLength(0);
            else if (expr.toString().endsWith("Rép")) expr.setLength(expr.length() - 3);
            else if (expr.length() > 0) expr.setLength(expr.length() - 1);
        } else if (k.equals("=")) {
            evaluate();
            return;
        } else if (k.equals("x²") || k.equals("x!") || k.equals("%")) {
            if (wasEval) { expr.setLength(0); expr.append("Rép"); }
            if (endsWithOperand()) expr.append(k.equals("x²") ? "²" : k.equals("x!") ? "!" : "%");
        } else if (k.length() == 1 && isBinaryOp(k.charAt(0))) {
            if (wasEval) { expr.setLength(0); expr.append("Rép"); }
            if (expr.length() > 0) {
                char last = expr.charAt(expr.length() - 1);
                if (isBinaryOp(last)) expr.setLength(expr.length() - 1);
            }
            if (expr.length() == 0 && !k.equals(MINUS)) expr.append("Rép");
            if (expr.length() > 0 && expr.charAt(expr.length() - 1) == '(' && !k.equals(MINUS)) { refresh(); return; }
            expr.append(k);
        } else if (k.equals(".")) {
            if (wasEval) expr.setLength(0);
            int i = expr.length() - 1;
            while (i >= 0 && Trilili.isDigit(expr.charAt(i))) i--;
            if (i >= 0 && expr.charAt(i) == '.') return;
            if (expr.length() == 0 || !Trilili.isDigit(expr.charAt(expr.length() - 1))) expr.append('0');
            expr.append('.');
        } else {
            if (wasEval && !k.equals(")")) expr.setLength(0);
            if (k.equals(")")) {
                int open = 0;
                for (int i = 0; i < expr.length(); i++) {
                    if (expr.charAt(i) == '(') open++;
                    else if (expr.charAt(i) == ')') open--;
                }
                if (open <= 0 || !endsWithOperand()) return;
            }
            expr.append(k);
        }
        refresh();
    }

    private String displayValue(double v) {
        return Trilili.show(v);
    }

    private void evaluate() {
        if (expr.length() == 0) return;
        String e = expr.toString();
        try {
            Expr.Result r = Expr.evaluate(e, ans);
            String res = displayValue(r.value);
            addHistory(e + " = " + res + " ‖ " + Trilili.formatDecimal(r.value));
            lastExpr = e;
            ans = r.value;
            prefs().edit().putLong("ans", Double.doubleToLongBits(ans)).putString("last", e).apply();
            expr.setLength(0);
            expr.append(res);
            justEvaluated = true;
            exprView.setText(e + " =");
            resultView.setText(res);
            decimalView.setText(showDecimal ? "en chiffres classiques : " + Trilili.formatDecimal(r.value) : "touche ici pour voir l'équivalent décimal");
            exprScroll.post(new Runnable() {
                public void run() { exprScroll.fullScroll(View.FOCUS_RIGHT); }
            });
        } catch (RuntimeException ex) {
            resultView.setText(ex.getMessage() == null ? "Erreur" : ex.getMessage());
        }
    }

    private void refresh() {
        if (exprView == null) return;
        exprView.setText(expr.length() == 0 ? "0" : expr);
        exprScroll.post(new Runnable() {
            public void run() { exprScroll.fullScroll(View.FOCUS_RIGHT); }
        });
        if (expr.length() == 0) {
            resultView.setText("");
            decimalView.setText("0 1 2 3 4 " + T + " 5 6 7 " + P + " 8 9   (touche pour " + (showDecimal ? "masquer" : "voir") + " le décimal)");
            return;
        }
        try {
            double v = Expr.eval(expr.toString(), ans);
            resultView.setText("= " + displayValue(v));
            decimalView.setText(showDecimal ? "en chiffres classiques : " + Trilili.formatDecimal(v) : "");
        } catch (RuntimeException ex) {
            resultView.setText("");
            decimalView.setText("");
        }
    }

    private void explainCurrent() {
        String e = justEvaluated && lastExpr != null ? lastExpr : expr.toString();
        if (e.length() == 0) {
            if (lastExpr == null) {
                showHtml("Explication", "<p>Tape un calcul (par exemple <b>4" + T + "7 + 368</b>), puis touche « Explication » : "
                        + "tu verras le calcul posé pas à pas, avec les retenues, comme à l'école — mais en trilili.</p>"
                        + "<p class='dim'>Fonctionne avec + − × ÷, l'escalier " + ST + ", les carrés (avec le théorème de trilili), puissances, racines, factorielles et le pour-cent trilili.</p>");
                return;
            }
            e = lastExpr;
        }
        try {
            Expr.Result r = Expr.evaluate(e, ans);
            showHtml("Explication", Methods.explainAll(e, r));
        } catch (RuntimeException ex) {
            Toast.makeText(this, "Calcul incomplet : " + (ex.getMessage() == null ? "erreur" : ex.getMessage()), Toast.LENGTH_SHORT).show();
        }
    }

    // ================================================================== FICHE

    private View buildFiche() {
        WebView w = webView();
        loadHtml(w, Fiche.html());
        return w;
    }

    // ================================================================== EXERCICES

    private View buildQuiz() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(14), dp(12), dp(14), dp(6));

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = label("EXERCICES", 15, KEY_TRI);
        title.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        title.setLetterSpacing(0.15f);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        qScore = label("", 13, TEXT_DIM);
        header.addView(qScore);
        root.addView(header);

        LinearLayout levels = new LinearLayout(this);
        levels.setPadding(0, dp(8), 0, dp(8));
        for (int i = 0; i < 3; i++) {
            final int l = i;
            TextView b = pill(Quiz.LEVELS[i], KEY_NUM, TEXT, new View.OnClickListener() {
                public void onClick(View v) {
                    level = l;
                    prefs().edit().putInt("level", level).apply();
                    updateLevelButtons();
                    nextQuestion();
                }
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            lp.rightMargin = dp(6);
            levels.addView(b, lp);
            levelButtons[i] = b;
        }
        root.addView(levels);

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER);
        card.setPadding(dp(16), dp(14), dp(16), dp(14));
        card.setBackground(rounded(PANEL, dp(24)));
        qText = label("", 24, TEXT);
        qText.setGravity(Gravity.CENTER);
        card.addView(qText, matchWrap());
        qAnswer = label("", 38, KEY_TRI);
        qAnswer.setGravity(Gravity.CENTER);
        qAnswer.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        card.addView(qAnswer, matchWrap());
        qFeedback = label("", 15, TEXT_DIM);
        qFeedback.setGravity(Gravity.CENTER);
        card.addView(qFeedback, matchWrap());
        LinearLayout qActions = new LinearLayout(this);
        qActions.setGravity(Gravity.CENTER);
        qActions.setPadding(0, dp(8), 0, 0);
        qExplainBtn = pill("📖 Voir la méthode", KEY_FN, KEY_TRI, new View.OnClickListener() {
            public void onClick(View v) {
                if (question != null) showHtml("Méthode", "<div class='card big'>" + Methods.esc(question.text.replace("?", Trilili.show(question.answer))) + "</div>" + question.explanation);
            }
        });
        qActions.addView(qExplainBtn);
        TextView skip = pill("Suivant →", KEY_NUM, TEXT, new View.OnClickListener() {
            public void onClick(View v) { nextQuestion(); }
        });
        LinearLayout.LayoutParams lps = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lps.leftMargin = dp(8);
        qActions.addView(skip, lps);
        card.addView(qActions, matchWrap());
        root.addView(card, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.15f));

        String[][] rows = {
                {P, "8", "9", "⌫"},
                {"5", "6", "7", MINUS},
                {"3", "4", T, "."},
                {"0", "1", "2", "OK"},
        };
        LinearLayout pad = new LinearLayout(this);
        pad.setOrientation(LinearLayout.VERTICAL);
        pad.setPadding(0, dp(8), 0, 0);
        for (String[] row : rows) {
            LinearLayout r = new LinearLayout(this);
            for (final String k : row) {
                int color = k.equals("OK") ? GOOD : k.equals(T) ? KEY_TRI : k.equals(P) ? KEY_PSI : (k.length() == 1 && Trilili.isDigit(k.charAt(0))) ? KEY_NUM : KEY_FN;
                int fg = k.equals("OK") ? 0xFF06210F : k.equals(T) ? 0xFF1A1200 : k.equals(P) ? 0xFF042A26 : TEXT;
                View kv = key(k, color, fg, k.equals("OK") ? 20 : 26, k.equals(T) ? "trilili" : k.equals(P) ? "psilili" : null, new View.OnClickListener() {
                    public void onClick(View v) {
                        v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                        onQuizKey(k);
                    }
                });
                r.addView(kv, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
            }
            pad.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        }
        root.addView(pad, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.6f));
        updateLevelButtons();
        return root;
    }

    private void updateLevelButtons() {
        for (int i = 0; i < 3; i++) {
            levelButtons[i].setBackground(new RippleDrawable(ColorStateList.valueOf(0x44FFFFFF), rounded(i == level ? KEY_OP : KEY_NUM, dp(18)), null));
        }
    }

    private void updateScore() {
        qScore.setText("Score " + Trilili.toBase(score) + "/" + Trilili.toBase(total) + "   série " + Trilili.toBase(streak) + "   record " + Trilili.toBase(best));
    }

    private void nextQuestion() {
        question = quiz.next(level);
        answered = false;
        answer.setLength(0);
        qText.setText(question.text);
        qAnswer.setText("_");
        qFeedback.setText("Réponds en trilili");
        qFeedback.setTextColor(TEXT_DIM);
        qExplainBtn.setVisibility(View.GONE);
        updateScore();
    }

    private void onQuizKey(String k) {
        if (answered) {
            if (k.equals("OK")) nextQuestion();
            return;
        }
        if (k.equals("⌫")) {
            if (answer.length() > 0) answer.setLength(answer.length() - 1);
        } else if (k.equals(MINUS)) {
            if (answer.length() == 0) answer.append(MINUS);
        } else if (k.equals(".")) {
            if (answer.indexOf(".") < 0) answer.append(answer.length() == 0 ? "0." : ".");
        } else if (k.equals("OK")) {
            if (answer.length() == 0) return;
            answered = true;
            total++;
            if (question.check(answer.toString())) {
                score++;
                streak++;
                best = Math.max(best, streak);
                qFeedback.setText("Bravo ! ✔   (OK = question suivante)");
                qFeedback.setTextColor(GOOD);
            } else {
                streak = 0;
                qFeedback.setText("Pas tout à fait : la réponse est " + Trilili.show(question.answer) + "\nRegarde la méthode ↓");
                qFeedback.setTextColor(BAD);
            }
            prefs().edit().putInt("best", best).apply();
            qExplainBtn.setVisibility(View.VISIBLE);
            updateScore();
            return;
        } else if (answer.length() < 14) {
            answer.append(k);
        }
        qAnswer.setText(answer.length() == 0 ? "_" : answer);
    }

    // ================================================================== CONVERTISSEUR

    private View buildConverter() {
        ScrollView sv = new ScrollView(this);
        sv.setFillViewport(true);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(14), dp(12), dp(14), dp(12));
        sv.addView(root);

        TextView title = label("CONVERTISSEUR", 15, KEY_TRI);
        title.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        title.setLetterSpacing(0.15f);
        root.addView(title);

        root.addView(label("Nombre en chiffres classiques (décimal)", 13, TEXT_DIM), matchWrap());
        final EditText dec = field("ex. 2026");
        dec.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED);
        root.addView(dec, matchWrap());

        TextView l2 = label("Nombre en trilili (tape T pour " + T + " et P pour " + P + ")", 13, TEXT_DIM);
        l2.setPadding(0, dp(10), 0, 0);
        root.addView(l2, matchWrap());
        final EditText tri = field("ex. 1" + T + P + "2");
        tri.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS);
        root.addView(tri, matchWrap());

        LinearLayout row = new LinearLayout(this);
        row.setPadding(0, dp(10), 0, dp(6));
        final TextView useBtn = pill("→ Calculatrice", KEY_OP, TEXT, null);
        row.addView(useBtn);
        root.addView(row);

        final WebView w = webView();
        root.addView(w, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        loadHtml(w, Fiche.page(convIntro()));

        final boolean[] guard = {false};
        final double[] value = {Double.NaN};
        dec.addTextChangedListener(new SimpleWatcher() {
            public void afterTextChanged(Editable s) {
                if (guard[0]) return;
                try {
                    double v = Double.parseDouble(s.toString().replace(',', '.'));
                    value[0] = v;
                    guard[0] = true;
                    tri.setText(Trilili.show(v));
                    guard[0] = false;
                    String html = "<div class='card big'>" + Trilili.formatDecimal(v) + " = <span class='gold'>" + Trilili.show(v) + "</span> en trilili</div>";
                    if (v == Math.floor(v) && Math.abs(v) < 1e15) html += Methods.decToTri((long) v);
                    else html += fracExplain(v);
                    loadHtml(w, Fiche.page(html));
                } catch (RuntimeException e) {
                    value[0] = Double.NaN;
                    if (s.length() == 0) loadHtml(w, Fiche.page(convIntro()));
                }
            }
        });
        tri.addTextChangedListener(new SimpleWatcher() {
            public void afterTextChanged(Editable s) {
                if (guard[0]) return;
                String txt = s.toString().trim();
                // remplacer T par Ŧ pendant la frappe
                if (txt.indexOf('T') >= 0 || txt.indexOf('t') >= 0 || txt.indexOf('P') >= 0 || txt.indexOf('p') >= 0) {
                    guard[0] = true;
                    String fixed = txt.replace('T', Trilili.TRILILI).replace('t', Trilili.TRILILI).replace('P', Trilili.PSILILI).replace('p', Trilili.PSILILI);
                    tri.setText(fixed);
                    tri.setSelection(fixed.length());
                    guard[0] = false;
                    txt = fixed;
                }
                try {
                    double v = Trilili.parse(txt);
                    value[0] = v;
                    guard[0] = true;
                    dec.setText(Trilili.formatDecimal(v).replace(Trilili.MINUS, '-'));
                    guard[0] = false;
                    String html = "<div class='card big'><span class='gold'>" + Methods.esc(txt) + "</span> en trilili = " + Trilili.formatDecimal(v) + "</div>"
                            + Methods.triToDec(txt.replace('-', Trilili.MINUS));
                    loadHtml(w, Fiche.page(html));
                } catch (RuntimeException e) {
                    value[0] = Double.NaN;
                    if (txt.length() > 0) loadHtml(w, Fiche.page("<p class='dim'>Chiffres trilili autorisés : 0 1 2 3 4 " + T + " 5 6 7 " + P + " 8 9 (et un point pour la virgule).</p>"));
                }
            }
        });
        useBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                if (Double.isNaN(value[0])) {
                    Toast.makeText(MainActivity.this, "Écris d'abord un nombre", Toast.LENGTH_SHORT).show();
                    return;
                }
                String r = Trilili.show(value[0]);
                if (justEvaluated || !endsWithOperand()) {
                    if (justEvaluated) expr.setLength(0);
                    justEvaluated = false;
                    expr.append(r.startsWith(MINUS) ? "(" + r + ")" : r);
                } else {
                    expr.append("×").append(r.startsWith(MINUS) ? "(" + r + ")" : r);
                }
                refresh();
                selectTab(0);
            }
        });
        return sv;
    }

    private String convIntro() {
        StringBuilder sb = new StringBuilder("<p class='hint'>Écris un nombre dans une des deux cases : l'autre se remplit, et la méthode s'affiche ici.</p>");
        sb.append("<table class='conv'><tr><th>décimal</th><th>trilili</th><th>décimal</th><th>trilili</th></tr>");
        int[] a = {5, 6, 9, 10, 11, 12, 13, 24, 60, 100};
        int[] b = {143, 144, 288, 365, 500, 1000, 1728, 2026, 2500, 10000};
        for (int i = 0; i < a.length; i++) {
            sb.append("<tr><td>").append(a[i]).append("</td><td class='gold'>").append(Trilili.toBase(a[i])).append("</td><td>")
                    .append(b[i]).append("</td><td class='gold'>").append(Trilili.toBase(b[i])).append("</td></tr>");
        }
        return sb.append("</table>").toString();
    }

    private String fracExplain(double v) {
        double f = Math.abs(v) - Math.floor(Math.abs(v));
        StringBuilder sb = new StringBuilder("<h3>Partie après la virgule</h3><p class='hint'>Partie entière : "
                + Trilili.toBase((long) Math.floor(Math.abs(v))) + ". Pour la partie après la virgule, on la multiplie par douze : la partie entière du résultat donne le chiffre suivant.</p><ol>");
        for (int i = 0; i < 8 && f > 1e-12; i++) {
            double m = f * Trilili.BASE;
            int d = (int) Math.floor(m + 1e-9);
            if (d > Trilili.BASE - 1) d = Trilili.BASE - 1;
            sb.append("<li>").append(Trilili.formatDecimal(f)).append(" × 12 = ").append(Trilili.formatDecimal(m)).append(" → chiffre <b class='gold'>")
                    .append(Trilili.digit(d)).append("</b></li>");
            f = m - d;
        }
        return sb.append("</ol>").toString();
    }

    private EditText field(String hint) {
        EditText e = new EditText(this);
        e.setHint(hint);
        e.setHintTextColor(0xFF5B5285);
        e.setTextColor(TEXT);
        e.setTextSize(22);
        e.setSingleLine(true);
        e.setPadding(dp(14), dp(10), dp(14), dp(10));
        e.setBackground(rounded(PANEL, dp(14)));
        return e;
    }

    abstract static class SimpleWatcher implements TextWatcher {
        public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
        public void onTextChanged(CharSequence s, int a, int b, int c) {}
    }

    // ================================================================== historique / préférences

    private SharedPreferences prefs() {
        return getSharedPreferences("trilili", Context.MODE_PRIVATE);
    }

    private void loadPrefs() {
        SharedPreferences p = prefs();
        String h = p.getString("history", "");
        if (h.length() > 0) for (String line : h.split("\n")) if (line.contains(" ‖ ")) history.add(line);
        ans = Double.longBitsToDouble(p.getLong("ans", Double.doubleToLongBits(0)));
        showDecimal = p.getBoolean("dec", true);
        level = p.getInt("level", 0);
        best = p.getInt("best", 0);
        lastExpr = p.getString("last", null);
    }

    private void addHistory(String line) {
        history.add(0, line);
        while (history.size() > 100) history.remove(history.size() - 1);
        StringBuilder sb = new StringBuilder();
        for (String s : history) { if (sb.length() > 0) sb.append('\n'); sb.append(s); }
        prefs().edit().putString("history", sb.toString()).apply();
    }

    private void showHistory() {
        if (history.isEmpty()) {
            Toast.makeText(this, "Aucun calcul pour l'instant", Toast.LENGTH_SHORT).show();
            return;
        }
        final String[] items = new String[history.size()];
        for (int i = 0; i < items.length; i++) {
            String[] parts = history.get(i).split(" ‖ ");
            items[i] = parts[0] + (showDecimal && parts.length > 1 ? "   (" + parts[1] + ")" : "");
        }
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Historique — touche un calcul pour le revoir")
                .setItems(items, new android.content.DialogInterface.OnClickListener() {
                    public void onClick(android.content.DialogInterface d, int which) {
                        String line = history.get(which).split(" ‖ ")[0];
                        int eq = line.lastIndexOf(" = ");
                        expr.setLength(0);
                        expr.append(line.substring(0, eq));
                        justEvaluated = false;
                        refresh();
                    }
                })
                .setNegativeButton("Effacer", new android.content.DialogInterface.OnClickListener() {
                    public void onClick(android.content.DialogInterface d, int w) {
                        history.clear();
                        prefs().edit().remove("history").apply();
                    }
                })
                .setPositiveButton("Fermer", null)
                .show();
    }
}
