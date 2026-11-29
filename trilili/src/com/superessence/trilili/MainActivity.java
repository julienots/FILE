package com.superessence.trilili;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

public class MainActivity extends Activity {

    private static final int BG = 0xFF0E0B1A;
    private static final int PANEL = 0xFF1A1530;
    private static final int KEY_NUM = 0xFF262040;
    private static final int KEY_FN = 0xFF332A55;
    private static final int KEY_OP = 0xFF6C4BF4;
    private static final int KEY_EQ = 0xFFFF7A59;
    private static final int KEY_TRI = 0xFFE3B341;
    private static final int TEXT = 0xFFF2EEFF;
    private static final int TEXT_DIM = 0xFF9C93C4;

    private final String T = String.valueOf(Trilili.TRILILI);

    private TextView exprView;
    private TextView resultView;
    private TextView decimalView;
    private HorizontalScrollView exprScroll;

    private final StringBuilder expr = new StringBuilder();
    private double ans = 0;
    private boolean justEvaluated = false;
    private final List<String> history = new ArrayList<String>();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        loadHistory();
        if (savedInstanceState != null) {
            expr.append(savedInstanceState.getString("expr", ""));
            ans = savedInstanceState.getDouble("ans", 0);
        }
        setContentView(buildUi());
        refresh();
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putString("expr", expr.toString());
        out.putDouble("ans", ans);
    }

    // ------------------------------------------------------------------ UI

    private int dp(float v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics());
    }

    private View buildUi() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(BG);
        root.setPadding(dp(12), dp(12), dp(12), dp(12));

        // En-tête
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = new TextView(this);
        title.setText("TRILILI CALC");
        title.setTextColor(KEY_TRI);
        title.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        title.setLetterSpacing(0.15f);
        title.setTextSize(15);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        header.addView(smallButton("Convertir", new View.OnClickListener() {
            public void onClick(View v) { showConverter(); }
        }));
        header.addView(smallButton("Historique", new View.OnClickListener() {
            public void onClick(View v) { showHistory(); }
        }));
        header.addView(smallButton("?", new View.OnClickListener() {
            public void onClick(View v) { showHelp(); }
        }));
        root.addView(header);

        // Écran
        LinearLayout screen = new LinearLayout(this);
        screen.setOrientation(LinearLayout.VERTICAL);
        screen.setGravity(Gravity.BOTTOM | Gravity.END);
        screen.setPadding(dp(18), dp(14), dp(18), dp(14));
        screen.setBackground(rounded(PANEL, dp(24)));

        exprScroll = new HorizontalScrollView(this);
        exprScroll.setHorizontalScrollBarEnabled(false);
        exprView = new TextView(this);
        exprView.setTextColor(TEXT);
        exprView.setTextSize(34);
        exprView.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        exprView.setSingleLine(true);
        exprView.setGravity(Gravity.END);
        exprScroll.addView(exprView);
        LinearLayout.LayoutParams lpScroll = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lpScroll.gravity = Gravity.END;
        screen.addView(exprScroll, lpScroll);

        resultView = new TextView(this);
        resultView.setTextColor(KEY_TRI);
        resultView.setTextSize(26);
        resultView.setGravity(Gravity.END);
        resultView.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        screen.addView(resultView, matchWrap());

        decimalView = new TextView(this);
        decimalView.setTextColor(TEXT_DIM);
        decimalView.setTextSize(14);
        decimalView.setGravity(Gravity.END);
        screen.addView(decimalView, matchWrap());

        LinearLayout.LayoutParams lpScreen = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 0.9f);
        lpScreen.topMargin = dp(10);
        lpScreen.bottomMargin = dp(10);
        root.addView(screen, lpScreen);

        // Clavier : chiffres dans l'ordre 0 1 2 3 4 Ŧ 5 6 7 8 9 (lecture de bas en haut)
        String[][] rows = {
                {"x!", "%", "π", "Rép"},
                {"C", "(", ")", "⌫"},
                {"√", "x²", "^", "÷"},
                {"7", "8", "9", "×"},
                {T, "5", "6", "−"},
                {"2", "3", "4", "+"},
                {"0", "1", ".", "="},
        };
        LinearLayout pad = new LinearLayout(this);
        pad.setOrientation(LinearLayout.VERTICAL);
        for (String[] row : rows) {
            LinearLayout r = new LinearLayout(this);
            r.setOrientation(LinearLayout.HORIZONTAL);
            for (String k : row) r.addView(key(k), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
            pad.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        }
        root.addView(pad, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 2.6f));
        return root;
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private GradientDrawable rounded(int color, float radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(radius);
        return g;
    }

    private TextView smallButton(String label, View.OnClickListener l) {
        TextView b = new TextView(this);
        b.setText(label);
        b.setTextColor(TEXT_DIM);
        b.setTextSize(13);
        b.setPadding(dp(10), dp(8), dp(10), dp(8));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x33FFFFFF), null, rounded(Color.WHITE, dp(12))));
        b.setOnClickListener(l);
        return b;
    }

    private View key(final String label) {
        int color;
        int textColor = TEXT;
        if (label.equals("=")) color = KEY_EQ;
        else if (label.equals(T)) { color = KEY_TRI; textColor = 0xFF1A1200; }
        else if ("+−×÷".contains(label)) color = KEY_OP;
        else if (label.length() == 1 && (Trilili.isDigit(label.charAt(0)) || label.equals("."))) color = KEY_NUM;
        else color = KEY_FN;

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setPadding(dp(4), dp(4), dp(4), dp(4));

        LinearLayout btn = new LinearLayout(this);
        btn.setOrientation(LinearLayout.VERTICAL);
        btn.setGravity(Gravity.CENTER);
        btn.setBackground(new RippleDrawable(ColorStateList.valueOf(0x55FFFFFF), rounded(color, dp(22)), null));
        btn.setClickable(true);
        btn.setElevation(dp(2));

        TextView t = new TextView(this);
        t.setText(label);
        t.setTextColor(textColor);
        t.setGravity(Gravity.CENTER);
        boolean digit = color == KEY_NUM || label.equals(T);
        t.setTextSize(digit ? 28 : 21);
        t.setTypeface(Typeface.create(digit ? "sans-serif" : "sans-serif-medium", Typeface.NORMAL));
        btn.addView(t);
        if (label.equals(T)) {
            TextView sub = new TextView(this);
            sub.setText("trilili");
            sub.setTextColor(0xFF3A2A00);
            sub.setTextSize(10);
            sub.setGravity(Gravity.CENTER);
            btn.addView(sub);
        }
        btn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                onKey(label);
            }
        });
        if (label.equals("⌫")) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View v) { onKey("C"); return true; }
            });
        }
        if (label.equals(T)) {
            btn.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View v) {
                    Toast.makeText(MainActivity.this, T + " = trilili, le chiffre entre 4 et 5", Toast.LENGTH_SHORT).show();
                    return true;
                }
            });
        }
        box.addView(btn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        return box;
    }

    // ------------------------------------------------------------------ logique

    private boolean endsWithOperand() {
        if (expr.length() == 0) return false;
        char c = expr.charAt(expr.length() - 1);
        return Trilili.isDigit(c) || c == ')' || c == 'π' || c == '²' || c == '%' || c == '!' || c == 'p';
    }

    private void onKey(String k) {
        boolean wasEval = justEvaluated;
        justEvaluated = false;
        if (k.equals("C")) {
            expr.setLength(0);
        } else if (k.equals("⌫")) {
            if (wasEval) expr.setLength(0);
            else if (expr.length() >= 3 && expr.toString().endsWith("Rép")) expr.setLength(expr.length() - 3);
            else if (expr.length() > 0) expr.setLength(expr.length() - 1);
        } else if (k.equals("=")) {
            evaluate();
            return;
        } else if (k.equals("x²")) {
            if (endsWithOperand()) expr.append('²');
        } else if (k.equals("x!")) {
            if (endsWithOperand()) expr.append('!');
        } else if (k.equals("%")) {
            if (endsWithOperand()) expr.append('%');
        } else if ("+−×÷^".contains(k)) {
            if (wasEval) { expr.setLength(0); expr.append("Rép"); }
            if (expr.length() > 0) {
                char last = expr.charAt(expr.length() - 1);
                if ("+−×÷^".indexOf(last) >= 0) expr.setLength(expr.length() - 1);
            }
            if (expr.length() == 0 && !k.equals("−")) expr.append("Rép");
            expr.append(k);
        } else if (k.equals(".")) {
            if (wasEval) expr.setLength(0);
            int i = expr.length() - 1;
            while (i >= 0 && Trilili.isDigit(expr.charAt(i))) i--;
            if (i >= 0 && expr.charAt(i) == '.') return;
            if (!endsWithOperand()) expr.append('0');
            expr.append('.');
        } else {
            // chiffre, (, ), √, π, Rép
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

    private void evaluate() {
        if (expr.length() == 0) return;
        String e = expr.toString();
        try {
            double v = Trilili.eval(e, ans);
            if (Double.isNaN(v) || Double.isInfinite(v)) throw new ArithmeticException("Résultat trop grand");
            String res = Trilili.format(v);
            addHistory(e + " = " + res + "   (" + Trilili.formatDecimal(v) + ")");
            ans = v;
            expr.setLength(0);
            expr.append(res.startsWith("-") ? "−" + res.substring(1) : res);
            justEvaluated = true;
            exprView.setText(expr);
            resultView.setText("");
            decimalView.setText("décimal : " + Trilili.formatDecimal(v));
        } catch (RuntimeException ex) {
            resultView.setText(ex.getMessage() == null ? "Erreur" : ex.getMessage());
        }
    }

    private void refresh() {
        exprView.setText(expr.length() == 0 ? "0" : expr);
        exprScroll.post(new Runnable() {
            public void run() { exprScroll.fullScroll(View.FOCUS_RIGHT); }
        });
        if (expr.length() == 0) {
            resultView.setText("");
            decimalView.setText("0 1 2 3 4 " + T + " 5 6 7 8 9");
            return;
        }
        try {
            double v = Trilili.eval(expr.toString(), ans);
            if (Double.isNaN(v) || Double.isInfinite(v)) throw new ArithmeticException();
            resultView.setText("= " + Trilili.format(v));
            decimalView.setText("décimal : " + Trilili.formatDecimal(v));
        } catch (RuntimeException ex) {
            resultView.setText("");
            decimalView.setText("");
        }
    }

    // ------------------------------------------------------------------ historique

    private SharedPreferences prefs() {
        return getSharedPreferences("trilili", Context.MODE_PRIVATE);
    }

    private void loadHistory() {
        String h = prefs().getString("history", "");
        if (h.length() > 0) for (String line : h.split("\n")) history.add(line);
        ans = Double.longBitsToDouble(prefs().getLong("ans", Double.doubleToLongBits(0)));
    }

    private void addHistory(String line) {
        history.add(0, line);
        while (history.size() > 100) history.remove(history.size() - 1);
        StringBuilder sb = new StringBuilder();
        for (String s : history) { if (sb.length() > 0) sb.append('\n'); sb.append(s); }
        prefs().edit().putString("history", sb.toString()).apply();
    }

    @Override
    protected void onPause() {
        super.onPause();
        prefs().edit().putLong("ans", Double.doubleToLongBits(ans)).apply();
    }

    private void showHistory() {
        if (history.isEmpty()) {
            Toast.makeText(this, "Aucun calcul pour l'instant", Toast.LENGTH_SHORT).show();
            return;
        }
        final String[] items = history.toArray(new String[0]);
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Historique")
                .setItems(items, new android.content.DialogInterface.OnClickListener() {
                    public void onClick(android.content.DialogInterface d, int which) {
                        String line = items[which];
                        String result = line.substring(line.indexOf(" = ") + 3, line.lastIndexOf("   ("));
                        expr.setLength(0);
                        expr.append(result.startsWith("-") ? "−" + result.substring(1) : result);
                        justEvaluated = true;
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

    // ------------------------------------------------------------------ convertisseur

    private void showConverter() {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(8), dp(20), dp(0));

        final EditText dec = new EditText(this);
        dec.setHint("Nombre décimal (ex. 16)");
        dec.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED);
        box.addView(dec);

        final TextView out = new TextView(this);
        out.setTextSize(22);
        out.setTextColor(KEY_TRI);
        out.setPadding(0, dp(12), 0, dp(4));
        box.addView(out);

        final TextView table = new TextView(this);
        table.setTextColor(TEXT_DIM);
        table.setTextSize(13);
        StringBuilder sb = new StringBuilder("Compter en trilili :\n");
        for (int i = 0; i <= 24; i++) {
            sb.append(i).append(" → ").append(Trilili.format(i));
            sb.append(i % 3 == 2 ? "\n" : "     ");
        }
        table.setText(sb.toString());
        box.addView(table);

        dec.addTextChangedListener(new android.text.TextWatcher() {
            public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            public void onTextChanged(CharSequence s, int a, int b, int c) {}
            public void afterTextChanged(android.text.Editable s) {
                try {
                    double v = Double.parseDouble(s.toString().replace(',', '.'));
                    out.setText("trilili : " + Trilili.format(v));
                } catch (RuntimeException e) {
                    out.setText("");
                }
            }
        });

        new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Décimal → Trilili")
                .setView(box)
                .setPositiveButton("Utiliser", new android.content.DialogInterface.OnClickListener() {
                    public void onClick(android.content.DialogInterface d, int w) {
                        try {
                            double v = Double.parseDouble(dec.getText().toString().replace(',', '.'));
                            String r = Trilili.format(v);
                            if (justEvaluated || !endsWithOperand()) {
                                if (justEvaluated) expr.setLength(0);
                                expr.append(r.startsWith("-") ? "(−" + r.substring(1) + ")" : r);
                                justEvaluated = false;
                                refresh();
                            }
                        } catch (RuntimeException ignored) {
                        }
                    }
                })
                .setNegativeButton("Fermer", null)
                .show();
    }

    private void showHelp() {
        String msg = "Le trilili (" + T + ") est un nouveau chiffre placé entre 4 et 5.\n\n"
                + "Les chiffres sont donc : 0 1 2 3 4 " + T + " 5 6 7 8 9 (onze chiffres).\n\n"
                + "Comme pour les dizaines, après 9 on écrit 10 (qui vaut onze), puis 11, 12, 13, 14, 1" + T + ", 15… "
                + "jusqu'à 99, puis 100.\n\n"
                + "Exemples :\n"
                + "  4 + 1 = " + T + "\n"
                + "  " + T + " + 1 = 5\n"
                + "  9 + 1 = 10\n"
                + "  " + T + " × 2 = 9\n"
                + "  10 ÷ 2 = " + Trilili.format(5.5) + "\n\n"
                + "Touches : √ racine, x² carré, ^ puissance, x! factorielle, % pourcent, π, "
                + "Rép = dernier résultat. Appui long sur ⌫ pour tout effacer. "
                + "La ligne « décimal » montre la valeur dans les chiffres classiques.";
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Le chiffre trilili")
                .setMessage(msg)
                .setPositiveButton("Compris", null)
                .show();
    }
}
