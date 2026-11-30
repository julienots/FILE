package com.superessence.trilili;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Handler;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Calculatrice scientifique trilili façon Casio : écran LCD à deux lignes avec curseur,
 * touches SHIFT / ALPHA, variables, mémoire, rappel des calculs, S⇔D, modes FIX / SCI, DEG / RAD / GRA.
 */
final class CalcPanel {

    // couleurs du boîtier
    private static final int BODY = 0xFF1E2026;
    private static final int K_CTRL = 0xFF34373F;
    private static final int K_FN = 0xFF2C2F36;
    private static final int K_NUM = 0xFFE4E5EA;
    private static final int K_DEL = 0xFFE8892B;
    private static final int K_EQ = 0xFF3B6FE0;
    private static final int SHIFT_COL = 0xFFF2B33D;
    private static final int ALPHA_COL = 0xFFFF6FAE;
    private static final int LCD = 0xFFC6D2B4;
    private static final int LCD_INK = 0xFF18210F;
    private static final int LCD_DIM = 0xFF5D6B4F;

    private static final String M = String.valueOf(Trilili.MINUS);
    private static final String T = Trilili.T, P = Trilili.P, ST = String.valueOf(Expr.STAIRS);

    /** Affichage d'un code interne. */
    static final Map<String, String> DISPLAY = new LinkedHashMap<String, String>();
    static {
        DISPLAY.put(Expr.F_ASIN + "(", "sin⁻¹(");
        DISPLAY.put(Expr.F_ACOS + "(", "cos⁻¹(");
        DISPLAY.put(Expr.F_ATAN + "(", "tan⁻¹(");
        DISPLAY.put(Expr.F_SIN + "(", "sin(");
        DISPLAY.put(Expr.F_COS + "(", "cos(");
        DISPLAY.put(Expr.F_TAN + "(", "tan(");
        DISPLAY.put(Expr.F_LOG + "(", "log(");
        DISPLAY.put(Expr.F_LN + "(", "ln(");
        DISPLAY.put(Expr.F_ABS + "(", "Abs(");
        DISPLAY.put(Expr.F_INT + "(", "∫(");
        DISPLAY.put(Expr.F_DER + "(", "d/dx(");
        DISPLAY.put(Expr.F_SUM + "(", "Σ(");
        DISPLAY.put(Expr.F_CBRT + "(", "∛(");
        DISPLAY.put(Expr.CONST_E + "^(", "e^(");
        DISPLAY.put("10^(", "10^(");
        DISPLAY.put("×10^", "E");
        DISPLAY.put("√(", "√(");
        DISPLAY.put("⁻¹", "⁻¹");
        DISPLAY.put("Rép", "Rép");
        DISPLAY.put(String.valueOf(Expr.RAN), "Ran#");
        DISPLAY.put(String.valueOf(Expr.CONST_E), "e");
        DISPLAY.put(String.valueOf(Expr.NPR), "P");
        DISPLAY.put(String.valueOf(Expr.NCR), "C");
    }

    static String disp(String code) {
        String d = DISPLAY.get(code);
        return d != null ? d : code;
    }

    static String display(List<String> toks) {
        StringBuilder sb = new StringBuilder();
        for (String t : toks) sb.append(disp(t));
        return sb.toString();
    }

    static String internal(List<String> toks) {
        StringBuilder sb = new StringBuilder();
        for (String t : toks) sb.append(t);
        return sb.toString();
    }

    /** Découpe une chaîne interne en jetons (pour rappeler un calcul de l'historique). */
    static List<String> tokenize(String s) {
        List<String> out = new ArrayList<String>();
        int i = 0;
        outer:
        while (i < s.length()) {
            for (String code : DISPLAY.keySet()) {
                if (code.length() > 1 && s.startsWith(code, i)) { out.add(code); i += code.length(); continue outer; }
            }
            out.add(String.valueOf(s.charAt(i)));
            i++;
        }
        return out;
    }

    /** Une touche : action principale, action SHIFT, variable ALPHA. */
    private static final class K {
        final String label, action, shiftLabel, shiftAction, alpha;
        final int style; // 0 ctrl, 1 fn, 2 num, 3 del, 4 eq, 5 tri, 6 psi, 7 stairs

        K(String label, String action, String shiftLabel, String shiftAction, String alpha, int style) {
            this.label = label;
            this.action = action;
            this.shiftLabel = shiftLabel;
            this.shiftAction = shiftAction;
            this.alpha = alpha;
            this.style = style;
        }
    }

    private static K k(String label, String action, int style) {
        return new K(label, action, null, null, null, style);
    }

    private static K k(String label, String action, String sl, String sa, String alpha, int style) {
        return new K(label, action, sl, sa, alpha, style);
    }

    private static String ins(String code) {
        return "ins:" + code;
    }

    private final MainActivity act;
    private final List<String> toks = new ArrayList<String>();
    private int cursor = 0;
    private boolean shift, alpha, showingResult, fracMode, cursorOn = true, errorShown;
    private int pending = 0; // 1 = STO, 2 = RCL
    private double value = 0;
    private String lastDisplay = null, lastInternal = null;
    final Expr.Env env = new Expr.Env();
    int dispMode = 0, dispDigits = 4; // 0 Norm, 1 Fix, 2 Sci
    boolean showDecimal = true;
    private final List<String> history = new ArrayList<String>();
    private int histIndex = -1;

    private TextView indicators, input, result, sub;
    private HorizontalScrollView inputScroll;
    private final Handler blink = new Handler();
    private View root;

    CalcPanel(MainActivity act) {
        this.act = act;
        load();
        root = build();
        render();
        blink.postDelayed(new Runnable() {
            public void run() {
                cursorOn = !cursorOn;
                if (!showingResult) renderInput();
                blink.postDelayed(this, 530);
            }
        }, 530);
    }

    View view() {
        return root;
    }

    // ================================================================== sauvegarde

    private SharedPreferences prefs() {
        return act.prefs();
    }

    private void load() {
        SharedPreferences p = prefs();
        env.ans = Double.longBitsToDouble(p.getLong("ans", Double.doubleToLongBits(0)));
        for (int i = 0; i < env.vars.length; i++) env.vars[i] = Double.longBitsToDouble(p.getLong("var" + i, Double.doubleToLongBits(0)));
        env.angle = p.getInt("angle", Expr.DEG);
        dispMode = p.getInt("dispMode", 0);
        dispDigits = p.getInt("dispDigits", 4);
        showDecimal = p.getBoolean("dec", true);
        String h = p.getString("hist3", "");
        if (h.length() > 0) for (String line : h.split("\n")) history.add(line);
    }

    private void save() {
        SharedPreferences.Editor e = prefs().edit();
        e.putLong("ans", Double.doubleToLongBits(env.ans));
        for (int i = 0; i < env.vars.length; i++) e.putLong("var" + i, Double.doubleToLongBits(env.vars[i]));
        e.putInt("angle", env.angle).putInt("dispMode", dispMode).putInt("dispDigits", dispDigits).putBoolean("dec", showDecimal);
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < history.size() && i < 60; i++) { if (sb.length() > 0) sb.append('\n'); sb.append(history.get(i)); }
        e.putString("hist3", sb.toString());
        e.apply();
    }

    // ================================================================== construction

    private View build() {
        LinearLayout body = new LinearLayout(act);
        body.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[]{0xFF2A2D34, 0xFF17181C});
        body.setBackground(bg);
        body.setPadding(act.dp(10), act.dp(8), act.dp(10), act.dp(4));

        // bandeau
        LinearLayout brand = new LinearLayout(act);
        brand.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = new TextView(act);
        name.setText("TRILILI  fx-12");
        name.setTextColor(0xFFD9DCE3);
        name.setTypeface(Typeface.create("sans-serif-black", Typeface.BOLD_ITALIC));
        name.setTextSize(15);
        brand.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView model = new TextView(act);
        model.setText("NATURAL-TRILILI · 12 CHIFFRES");
        model.setTextColor(0xFF8A8F9C);
        model.setTextSize(9);
        model.setLetterSpacing(0.08f);
        brand.addView(model);
        body.addView(brand);

        // écran LCD
        LinearLayout lcd = new LinearLayout(act);
        lcd.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable lb = act.rounded(LCD, act.dp(10));
        lb.setStroke(act.dp(3), 0xFF0E0F12);
        lcd.setBackground(lb);
        lcd.setPadding(act.dp(10), act.dp(4), act.dp(10), act.dp(6));
        indicators = tv(10, LCD_INK);
        indicators.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        lcd.addView(indicators);
        inputScroll = new HorizontalScrollView(act);
        inputScroll.setHorizontalScrollBarEnabled(false);
        input = tv(22, LCD_INK);
        input.setTypeface(Typeface.MONOSPACE);
        input.setSingleLine(true);
        inputScroll.addView(input);
        lcd.addView(inputScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        result = tv(32, LCD_INK);
        result.setGravity(Gravity.END);
        result.setSingleLine(true);
        result.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        lcd.addView(result, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        sub = tv(11, LCD_DIM);
        sub.setGravity(Gravity.END);
        sub.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                showDecimal = !showDecimal;
                save();
                render();
            }
        });
        lcd.addView(sub, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams lpL = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lpL.topMargin = act.dp(4);
        lpL.bottomMargin = act.dp(4);
        body.addView(lcd, lpL);

        // claviers
        K[][] ctrl = {{
                k("SHIFT", "SHIFT", 0), k("ALPHA", "ALPHA", 0), k("◀", "LEFT", 0), k("▶", "RIGHT", 0),
                k("▲", "UP", 0), k("▼", "DOWN", 0), k("MODE", "MODE", "SETUP", "SETUP", null, 0)}};
        K[][] fn = {
                {k("x⁻¹", ins("⁻¹"), "x!", ins("!"), null, 1),
                        k("nCr", ins(String.valueOf(Expr.NCR)), "nPr", ins(String.valueOf(Expr.NPR)), null, 1),
                        k("∫", ins(Expr.F_INT + "("), "d/dx", ins(Expr.F_DER + "("), null, 1),
                        k(ST, ins(ST), "Σ", ins(Expr.F_SUM + "("), null, 7),
                        k("√", ins("√("), "∛", ins(Expr.F_CBRT + "("), null, 1),
                        k("x²", ins("²"), "x³", ins("³"), null, 1)},
                {k("^", ins("^"), "%", ins("%"), null, 1),
                        k("log", ins(Expr.F_LOG + "("), "10^", ins("10^("), null, 1),
                        k("ln", ins(Expr.F_LN + "("), "e^", ins(Expr.CONST_E + "^("), null, 1),
                        k("(−)", "NEG", "Abs", ins(Expr.F_ABS + "("), "A", 1),
                        k("π", ins("π"), "e", ins(String.valueOf(Expr.CONST_E)), "B", 1),
                        k("S⇔D", "SD", "Ran#", ins(String.valueOf(Expr.RAN)), null, 1)},
                {k("sin", ins(Expr.F_SIN + "("), "sin⁻¹", ins(Expr.F_ASIN + "("), "C", 1),
                        k("cos", ins(Expr.F_COS + "("), "cos⁻¹", ins(Expr.F_ACOS + "("), "D", 1),
                        k("tan", ins(Expr.F_TAN + "("), "tan⁻¹", ins(Expr.F_ATAN + "("), "Y", 1),
                        k("(", ins("("), null, null, null, 1),
                        k(")", ins(")"), ",", ins(","), "X", 1),
                        k("📖", "EXPL", null, null, null, 1)},
        };
        K[][] main = {
                {k(P, ins(P), 6), k("8", ins("8"), 2), k("9", ins("9"), 2), k("DEL", "DEL", 3), k("AC", "AC", "RESET", "RESET", null, 3)},
                {k("5", ins("5"), 2), k("6", ins("6"), 2), k("7", ins("7"), 2), k("×", ins("×"), 2), k("÷", ins("÷"), 2)},
                {k("3", ins("3"), 2), k("4", ins("4"), 2), k(T, ins(T), 5), k("+", ins("+"), 2), k("−", ins(M), 2)},
                {k("0", ins("0"), 2), k("1", ins("1"), 2), k("2", ins("2"), 2), k(".", ins("."), 2), k("×10ˣ", ins("×10^"), 2)},
                {k("M+", "M+", "M−", "M-", "M", 1), k("STO", "STO", "RCL", "RCL", null, 1), k("Rép", ins("Rép"), 2), k("=", "EQ", 4)},
        };
        body.addView(rows(ctrl, 0.55f), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 0.55f));
        body.addView(rows(fn, 3 * 0.85f), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 3 * 0.85f));
        View gap = new View(act);
        body.addView(gap, new LinearLayout.LayoutParams(1, act.dp(4)));
        body.addView(rows(main, 5f), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 5f));
        return body;
    }

    private TextView tv(float size, int color) {
        TextView t = new TextView(act);
        t.setTextSize(size);
        t.setTextColor(color);
        return t;
    }

    private View rows(K[][] keys, float weight) {
        LinearLayout col = new LinearLayout(act);
        col.setOrientation(LinearLayout.VERTICAL);
        for (K[] row : keys) {
            LinearLayout r = new LinearLayout(act);
            for (K key : row) {
                float w = key.action.equals("EQ") ? 2 : 1;
                r.addView(keyView(key), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, w));
            }
            col.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        }
        return col;
    }

    private View keyView(final K key) {
        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(act.dp(2), 0, act.dp(2), act.dp(3));

        boolean small = key.style == 0 || key.style == 1 || key.style == 7;
        if (true) { // étiquettes SHIFT (dorée) et ALPHA (rose) au-dessus de chaque touche, comme sur une Casio
            LinearLayout labels = new LinearLayout(act);
            TextView sl = tv(9, SHIFT_COL);
            sl.setText(key.shiftLabel == null ? " " : key.shiftLabel);
            sl.setSingleLine(true);
            labels.addView(sl, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            TextView al = tv(9, ALPHA_COL);
            al.setText(key.alpha == null ? "" : key.alpha);
            labels.addView(al);
            box.addView(labels);
        }

        int color, fg;
        switch (key.style) {
            case 0: color = K_CTRL; fg = 0xFFE8EAF0; break;
            case 1: color = K_FN; fg = 0xFFF2F3F7; break;
            case 3: color = K_DEL; fg = 0xFFFFFFFF; break;
            case 4: color = K_EQ; fg = 0xFFFFFFFF; break;
            case 5: color = 0xFFE3B341; fg = 0xFF1A1200; break;
            case 6: color = 0xFF5EEAD4; fg = 0xFF042A26; break;
            case 7: color = 0xFF7A3FC9; fg = 0xFFFFFFFF; break;
            default: color = K_NUM; fg = 0xFF15161A;
        }
        if (key.action.equals("SHIFT")) fg = SHIFT_COL;
        if (key.action.equals("ALPHA")) fg = ALPHA_COL;
        TextView b = tv(key.style == 0 ? 11 : key.style == 1 || key.style == 7 ? 15 : 22, fg);
        b.setText(key.label);
        b.setGravity(Gravity.CENTER);
        b.setSingleLine(true);
        b.setIncludeFontPadding(false);
        b.setTypeface(Typeface.create("sans-serif-medium", key.style == 0 ? Typeface.BOLD : Typeface.NORMAL));
        GradientDrawable shape = act.rounded(color, act.dp(key.style == 2 || key.style >= 3 ? 9 : 7));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x55FFFFFF), shape, null));
        b.setElevation(act.dp(2));
        b.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                press(key);
            }
        });
        if (key.label.equals(T) || key.label.equals(P) || key.label.equals(ST)) {
            b.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View v) {
                    String msg = key.label.equals(T) ? T + " = trilili, entre 4 et 5" : key.label.equals(P) ? P + " = psilili, entre 7 et 8"
                            : "a " + ST + " b = a + (a+1) + … + b";
                    Toast.makeText(act, msg, Toast.LENGTH_SHORT).show();
                    return true;
                }
            });
        }
        box.addView(b, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        return box;
    }

    // ================================================================== logique des touches

    private void press(K key) {
        if (alpha && key.alpha != null) {
            alpha = false;
            shift = false;
            useVariable(key.alpha);
            return;
        }
        if (pending != 0 && key.alpha != null) {
            useVariable(key.alpha);
            return;
        }
        String action = key.action;
        if (shift && key.shiftAction != null) action = key.shiftAction;
        boolean wasShift = shift;
        if (!action.equals("SHIFT")) shift = false;
        if (!action.equals("ALPHA")) alpha = false;
        if (pending != 0 && !action.equals("STO") && !action.equals("RCL")) {
            pending = 0;
        }
        if (action.equals("SHIFT")) { shift = !wasShift; alpha = false; }
        else if (action.equals("ALPHA")) { alpha = !alpha; shift = false; }
        else if (action.startsWith("ins:")) insert(action.substring(4));
        else if (action.equals("NEG")) { if (showingResult) { toks.clear(); cursor = 0; showingResult = false; } insert(M); }
        else if (action.equals("LEFT")) moveCursor(-1);
        else if (action.equals("RIGHT")) moveCursor(1);
        else if (action.equals("UP")) replay(1);
        else if (action.equals("DOWN")) replay(-1);
        else if (action.equals("DEL")) delete();
        else if (action.equals("AC")) clear();
        else if (action.equals("RESET")) confirmReset();
        else if (action.equals("EQ")) equals();
        else if (action.equals("SD")) { fracMode = !fracMode; }
        else if (action.equals("M+") || action.equals("M-")) memory(action.equals("M+") ? 1 : -1);
        else if (action.equals("STO")) pending = 1;
        else if (action.equals("RCL")) pending = 2;
        else if (action.equals("MODE")) Modes.showModeMenu(act, this);
        else if (action.equals("SETUP")) showSetup();
        else if (action.equals("EXPL")) explain();
        render();
    }

    private static boolean isOperand(String t) {
        if (t.length() == 0) return false;
        char c = t.charAt(t.length() - 1);
        return Trilili.isDigit(c) || c == ')' || c == 'π' || c == '²' || c == '³' || c == '¹' || c == '%' || c == '!'
                || c == 'p' || c == Expr.CONST_E || c == Expr.RAN || c == '.' || Expr.VARS.indexOf(c) >= 0;
    }

    private static boolean continuesResult(String code) {
        return code.equals("+") || code.equals(M) || code.equals("×") || code.equals("÷") || code.equals("^")
                || code.equals("²") || code.equals("³") || code.equals("⁻¹") || code.equals("!") || code.equals("%")
                || code.equals(ST) || code.equals(String.valueOf(Expr.NPR)) || code.equals(String.valueOf(Expr.NCR));
    }

    private void insert(String code) {
        errorShown = false;
        if (showingResult) {
            toks.clear();
            cursor = 0;
            if (continuesResult(code)) { toks.add("Rép"); cursor = 1; }
            showingResult = false;
        }
        if (toks.size() >= 99) { Toast.makeText(act, "Expression trop longue", Toast.LENGTH_SHORT).show(); return; }
        toks.add(cursor, code);
        cursor++;
        histIndex = -1;
    }

    /** Insère un nombre affiché (du convertisseur par exemple). */
    void insertValue(String shown) {
        List<String> parts = new ArrayList<String>();
        String s = shown.replace("…", "");
        boolean neg = s.startsWith(M);
        if (neg) s = s.substring(1);
        int e = s.indexOf(Trilili.EXP);
        String mant = e >= 0 ? s.substring(0, e) : s;
        for (char c : mant.toCharArray()) parts.add(String.valueOf(c));
        if (e >= 0) {
            parts.add("×10^");
            for (char c : s.substring(e + 1).toCharArray()) parts.add(String.valueOf(c));
        }
        if (showingResult) { toks.clear(); cursor = 0; showingResult = false; }
        if (cursor > 0 && isOperand(toks.get(cursor - 1))) { toks.add(cursor++, "×"); }
        if (neg) { toks.add(cursor++, "("); toks.add(cursor++, M); }
        for (String p : parts) toks.add(cursor++, p);
        if (neg) toks.add(cursor++, ")");
        render();
    }

    private void useVariable(String v) {
        if (pending == 1) {
            double x;
            try {
                x = showingResult || toks.isEmpty() ? value : Expr.eval(internal(toks), env);
            } catch (RuntimeException ex) {
                x = env.ans;
            }
            env.vars[Expr.VARS.indexOf(v)] = x;
            pending = 0;
            save();
            Toast.makeText(act, Trilili.show(x) + " → " + v, Toast.LENGTH_SHORT).show();
            render();
            return;
        }
        pending = 0;
        insert(v);
        render();
    }

    private void moveCursor(int d) {
        if (showingResult) {
            showingResult = false;
            cursor = d < 0 ? toks.size() : 0;
            return;
        }
        cursor = Math.max(0, Math.min(toks.size(), cursor + d));
    }

    private void replay(int d) {
        if (history.isEmpty()) return;
        histIndex = Math.max(0, Math.min(history.size() - 1, histIndex + d));
        if (d < 0 && histIndex < 0) histIndex = 0;
        toks.clear();
        toks.addAll(tokenize(history.get(histIndex)));
        cursor = toks.size();
        showingResult = false;
        errorShown = false;
    }

    private void delete() {
        errorShown = false;
        if (showingResult) { showingResult = false; cursor = toks.size(); }
        if (cursor > 0) { toks.remove(cursor - 1); cursor--; }
    }

    private void clear() {
        toks.clear();
        cursor = 0;
        showingResult = false;
        errorShown = false;
        fracMode = false;
        histIndex = -1;
    }

    private void confirmReset() {
        new AlertDialog.Builder(act, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Réinitialiser ?")
                .setMessage("Efface la mémoire M, les variables A B C D X Y, Rép et l'historique.")
                .setPositiveButton("Réinitialiser", new DialogInterface.OnClickListener() {
                    public void onClick(DialogInterface d, int w) {
                        for (int i = 0; i < env.vars.length; i++) env.vars[i] = 0;
                        env.ans = 0;
                        history.clear();
                        clear();
                        save();
                        render();
                    }
                })
                .setNegativeButton("Annuler", null).show();
    }

    private void equals() {
        if (toks.isEmpty()) return;
        String in = internal(toks);
        try {
            Expr.Result r = Expr.evaluate(in, env);
            value = r.value;
            env.ans = value;
            lastInternal = in;
            lastDisplay = display(toks);
            if (history.isEmpty() || !history.get(0).equals(in)) history.add(0, in);
            histIndex = -1;
            showingResult = true;
            errorShown = false;
            fracMode = false;
            save();
        } catch (RuntimeException ex) {
            errorShown = true;
            String msg = ex.getMessage() == null ? "Math ERROR" : ex.getMessage();
            result.setTag(msg);
        }
    }

    private void memory(int sign) {
        double x;
        try {
            x = showingResult ? value : toks.isEmpty() ? env.ans : Expr.eval(internal(toks), env);
            if (!showingResult && !toks.isEmpty()) equals();
        } catch (RuntimeException ex) {
            errorShown = true;
            result.setTag(ex.getMessage());
            return;
        }
        int mi = Expr.VARS.indexOf('M');
        env.vars[mi] += sign * x;
        save();
        Toast.makeText(act, "M = " + Trilili.show(env.vars[mi]), Toast.LENGTH_SHORT).show();
    }

    private void explain() {
        String in = !showingResult && !toks.isEmpty() ? internal(toks) : lastInternal;
        String shown = !showingResult && !toks.isEmpty() ? display(toks) : lastDisplay;
        if (in == null) {
            act.showHtml("Explication", "<p>Tape un calcul puis touche 📖 : il sera posé pas à pas, comme à l'école, en trilili.</p>"
                    + "<p class='dim'>Marche avec + − × ÷, l'escalier " + ST + ", les carrés (théorème de trilili), cubes, inverses, puissances, racines, "
                    + "factorielles, nPr, nCr, log (base douze), sin, cos, tan, ∫, d/dx, Σ…</p>");
            return;
        }
        try {
            act.showHtml("Explication", Methods.explainAll(shown, Expr.evaluate(in, env)));
        } catch (RuntimeException ex) {
            Toast.makeText(act, ex.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    // ================================================================== SETUP

    private void showSetup() {
        final String[] items = {
                "Angle : degrés (DEG)", "Angle : radians (RAD)", "Angle : grades (GRA)",
                "Affichage normal (Norm)", "Fix : chiffres après la virgule…", "Sci : notation scientifique…",
                (showDecimal ? "Masquer" : "Afficher") + " l'équivalent décimal"};
        new AlertDialog.Builder(act, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("SETUP")
                .setItems(items, new DialogInterface.OnClickListener() {
                    public void onClick(DialogInterface d, int w) {
                        if (w <= 2) env.angle = w;
                        else if (w == 3) dispMode = 0;
                        else if (w == 4 || w == 5) { pickDigits(w == 4 ? 1 : 2); return; }
                        else showDecimal = !showDecimal;
                        save();
                        render();
                    }
                }).show();
    }

    private void pickDigits(final int mode) {
        final String[] n = new String[mode == 1 ? 10 : 9];
        for (int i = 0; i < n.length; i++) n[i] = String.valueOf(Trilili.digit(mode == 1 ? i : i + 1)) + (mode == 1 ? " chiffre(s) après la virgule" : " chiffre(s) significatif(s)");
        new AlertDialog.Builder(act, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle(mode == 1 ? "Fix" : "Sci")
                .setItems(n, new DialogInterface.OnClickListener() {
                    public void onClick(DialogInterface d, int w) {
                        dispMode = mode;
                        dispDigits = mode == 1 ? w : w + 1;
                        save();
                        render();
                    }
                }).show();
    }

    // ================================================================== rendu

    String formatValue(double v) {
        if (fracMode) {
            String f = Trilili.fraction(v);
            if (f != null) return f;
        }
        if (dispMode == 1) return Trilili.fix(v, dispDigits);
        if (dispMode == 2) return Trilili.sci(v, Math.max(0, dispDigits - 1));
        return Trilili.show(v);
    }

    void render() {
        StringBuilder ind = new StringBuilder();
        if (shift) ind.append("S  ");
        if (alpha) ind.append("A  ");
        if (env.vars[Expr.VARS.indexOf('M')] != 0) ind.append("M  ");
        if (pending == 1) ind.append("STO  ");
        if (pending == 2) ind.append("RCL  ");
        ind.append(env.angle == Expr.DEG ? "D" : env.angle == Expr.RAD ? "R" : "G").append("  ");
        if (dispMode == 1) ind.append("FIX").append(Trilili.digit(dispDigits)).append("  ");
        if (dispMode == 2) ind.append("SCI").append(Trilili.digit(dispDigits)).append("  ");
        if (fracMode && showingResult) ind.append("a/b  ");
        indicators.setText(ind.toString());
        renderInput();
        if (errorShown) {
            String msg = String.valueOf(result.getTag());
            int c = msg.indexOf(':');
            result.setText(c > 0 ? msg.substring(0, c).trim() : msg);
            sub.setText(c > 0 ? msg.substring(c + 1).trim() + "   [AC] [◀] corriger" : "[AC] annuler   [◀][▶] corriger");
            result.setTextColor(LCD_INK);
            return;
        }
        if (showingResult) {
            result.setTextColor(LCD_INK);
            String fv = formatValue(value);
            result.setTextSize(fv.length() > 17 ? 20 : fv.length() > 13 ? 25 : 32);
            result.setText(fv);
            String dec = showDecimal ? "décimal : " + Trilili.formatDecimal(value) : "";
            if (fracMode && Trilili.fraction(value) == null) dec = "pas de fraction simple   " + dec;
            sub.setText(dec);
        } else {
            // aperçu en direct, en grisé
            String prev = "";
            String in = internal(toks);
            boolean heavy = in.indexOf(Expr.F_INT) >= 0 || in.indexOf(Expr.F_DER) >= 0 || in.indexOf(Expr.F_SUM) >= 0 || in.indexOf(Expr.RAN) >= 0;
            if (!toks.isEmpty() && !heavy) {
                try {
                    double v = Expr.eval(in, env);
                    prev = formatValue(v);
                } catch (RuntimeException ignored) {
                }
            }
            result.setTextColor(LCD_DIM);
            result.setTextSize(prev.length() > 17 ? 20 : prev.length() > 13 ? 25 : 32);
            result.setText(prev);
            sub.setText(toks.isEmpty() ? "0 1 2 3 4 " + T + " 5 6 7 " + P + " 8 9   ·   SHIFT+MODE = réglages" : "");
        }
    }

    private void renderInput() {
        SpannableStringBuilder sb = new SpannableStringBuilder();
        for (int i = 0; i <= toks.size(); i++) {
            if (i == cursor && !showingResult) {
                int st = sb.length();
                sb.append(cursorOn ? "│" : " ");
                sb.setSpan(new ForegroundColorSpan(0xFF2B3A1E), st, sb.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
            if (i < toks.size()) sb.append(disp(toks.get(i)));
        }
        if (toks.isEmpty() && showingResult) sb.append(" ");
        input.setText(sb);
        inputScroll.post(new Runnable() {
            public void run() {
                // garder le curseur visible
                if (cursor >= toks.size()) inputScroll.fullScroll(View.FOCUS_RIGHT);
            }
        });
    }

    /** Pour le convertisseur : peut-on ajouter un nombre ? */
    boolean isShowingResult() {
        return showingResult;
    }
}
