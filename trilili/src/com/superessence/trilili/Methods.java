package com.superessence.trilili;

import java.math.BigInteger;
import java.util.List;

/**
 * Explications pas à pas (en HTML) des calculs trilili : opérations posées avec retenues,
 * division posée, conversions. Tout est écrit avec les chiffres trilili.
 */
public final class Methods {
    private Methods() {}

    private static final int MAX_DIGITS = 16;
    private static final String T = Trilili.T;
    private static final String P = Trilili.P;
    private static final int B = Trilili.BASE;

    // ------------------------------------------------------------------ nombres à chiffres

    /** Nombre positif écrit en trilili : chiffres (valeurs) poids fort d'abord, et nombre de chiffres après la virgule. */
    static final class Fx {
        int[] d;
        int frac;

        static Fx of(double x) {
            String s = Trilili.format(Math.abs(x));
            Fx f = new Fx();
            int p = s.indexOf('.');
            String digits = p < 0 ? s : s.substring(0, p) + s.substring(p + 1);
            f.frac = p < 0 ? 0 : s.length() - p - 1;
            f.d = new int[digits.length()];
            for (int i = 0; i < digits.length(); i++) f.d[i] = Trilili.valueOf(digits.charAt(i));
            return f;
        }

        int intLen() { return d.length - frac; }

        /** Chiffre au rang k (0 = unités, -1 = 1er après la virgule…). */
        int at(int k) {
            int idx = intLen() - 1 - k;
            return idx >= 0 && idx < d.length ? d[idx] : 0;
        }
    }

    private static String dg(int v) {
        return String.valueOf(Trilili.digit(v));
    }

    /** Valeur décimale v écrite en trilili. */
    private static String tri(long v) {
        return Trilili.toBase(v);
    }

    private static String colName(int k) {
        String[] n = {"unités", "dizaines", "centaines", "milliers", "dizaines de milliers", "centaines de milliers", "millions"};
        if (k >= 0) return k < n.length ? n[k] : "rang " + (k + 1);
        int j = -k;
        return j == 1 ? "1er chiffre après la virgule" : j + "e chiffre après la virgule";
    }

    private static boolean tooBig(Fx a, Fx b) {
        return a.d.length > MAX_DIGITS || b.d.length > MAX_DIGITS;
    }

    // ------------------------------------------------------------------ rendu d'une opération posée

    /** rows : chaque ligne = tableau de cellules (même largeur). */
    private static String grid(String[][] rows, String[] classes, int pointCol) {
        StringBuilder sb = new StringBuilder("<table class='pose'>");
        for (int r = 0; r < rows.length; r++) {
            sb.append("<tr class='").append(classes[r]).append("'>");
            for (int c = 0; c < rows[r].length; c++) {
                String v = rows[r][c] == null ? "" : rows[r][c];
                sb.append("<td").append(c == pointCol ? " class='pt'" : "").append('>').append(v).append("</td>");
            }
            sb.append("</tr>");
        }
        return sb.append("</table>").toString();
    }

    // ------------------------------------------------------------------ addition

    public static String addition(double x, double y) {
        if (x < 0 || y < 0) return null;
        Fx a = Fx.of(x), b = Fx.of(y);
        if (tooBig(a, b)) return null;
        int L = Math.max(a.intLen(), b.intLen()), F = Math.max(a.frac, b.frac);
        int width = L + F + 2 + (F > 0 ? 1 : 0); // signe + retenue finale + virgule
        int[] res = new int[L + F + 1];
        int[] carryInto = new int[L + F + 2];
        StringBuilder ex = new StringBuilder("<ol>");
        int carry = 0;
        for (int k = -F, i = 0; k < L; k++, i++) {
            int da = a.at(k), db = b.at(k), sum = da + db + carry;
            ex.append("<li><b>").append(cap(colName(k))).append("</b> : ").append(dg(da)).append(" + ").append(dg(db));
            if (carry > 0) ex.append(" + ").append(carry).append(" (retenue)");
            ex.append(" = <b>").append(tri(sum)).append("</b>");
            if (sum >= Trilili.BASE) ex.append(" → on pose <b>").append(dg(sum - B)).append("</b> et on retient 1");
            else ex.append(" → on pose <b>").append(dg(sum)).append("</b>");
            ex.append("</li>");
            res[i] = sum % B;
            carry = sum / B;
            carryInto[i + 1] = carry;
        }
        if (carry > 0) {
            ex.append("<li>Il reste une retenue : on l'écrit devant → <b>1</b></li>");
            res[L + F] = carry;
        }
        ex.append("</ol>");
        String[][] rows = new String[5][width];
        fillRow(rows[1], a, L, F, width);
        fillRow(rows[2], b, L, F, width);
        rows[2][0] = "+";
        for (int c = 0; c < width; c++) rows[3][c] = "";
        // retenues
        for (int i = 1; i <= L + F; i++) if (carryInto[i] > 0) rows[0][colOf(i - F, F, width)] = "1";
        // résultat
        int top = carry > 0 ? L : L - 1;
        for (int k = -F; k <= top; k++) rows[4][colOf(k, F, width)] = dg(res[k + F]);
        trimLeadingZeros(rows[4], F, width);
        if (F > 0) rows[4][width - F - 1] = ".";
        String html = grid(rows, new String[]{"ret", "num", "num", "line", "res"}, F > 0 ? width - F - 1 : -1);
        return "<h3>Addition posée</h3><p class='hint'>On aligne les virgules, puis on additionne colonne par colonne en partant de la droite. "
                + "Dès qu'une colonne atteint 10 (une douzaine), on pose le chiffre des unités et on retient 1.</p>" + html + ex;
    }

    /** colonne d'affichage du rang k. */
    private static int colOf(int k, int F, int width) {
        int last = width - 1; // rang -F
        int col = last - (k + F);
        if (F > 0 && k >= 0) col -= 1; // la virgule
        return col;
    }

    private static void fillRow(String[] row, Fx x, int L, int F, int width) {
        for (int k = -x.frac; k < x.intLen(); k++) row[colOf(k, F, width)] = dg(x.at(k));
        if (F > 0) row[width - F - 1] = x.frac > 0 ? "." : "<span class='ghost'>.</span>";
        // compléter les zéros après la virgule pour l'alignement
        for (int k = -F; k < -x.frac; k++) row[colOf(k, F, width)] = "<span class='ghost'>0</span>";
    }

    private static void trimLeadingZeros(String[] row, int F, int width) {
        int unitCol = colOf(0, F, width);
        for (int c = 0; c < unitCol; c++) {
            if ("0".equals(row[c])) row[c] = null;
            else if (row[c] != null) break;
        }
    }

    // ------------------------------------------------------------------ soustraction

    public static String subtraction(double x, double y) {
        if (x < 0 || y < 0) return null;
        boolean swap = x < y;
        double big = swap ? y : x, small = swap ? x : y;
        Fx a = Fx.of(big), b = Fx.of(small);
        if (tooBig(a, b)) return null;
        int L = Math.max(a.intLen(), b.intLen()), F = Math.max(a.frac, b.frac);
        int width = L + F + 1 + (F > 0 ? 1 : 0);
        int[] res = new int[L + F];
        int[] borrowAt = new int[L + F + 1];
        StringBuilder ex = new StringBuilder();
        if (swap) {
            ex.append("<p class='hint'>").append(Trilili.show(x)).append(" est plus petit que ").append(Trilili.show(y))
                    .append(" : on calcule ").append(Trilili.show(y)).append(" − ").append(Trilili.show(x))
                    .append(" puis on met le signe − devant le résultat.</p>");
        }
        ex.append("<ol>");
        int borrow = 0;
        for (int k = -F, i = 0; k < L; k++, i++) {
            int da = a.at(k), db = b.at(k) + borrow;
            ex.append("<li><b>").append(cap(colName(k))).append("</b> : ");
            String bottom = borrow > 0 ? "(" + dg(b.at(k)) + " + 1 de retenue = " + tri(db) + ")" : dg(db);
            if (da >= db) {
                ex.append(dg(da)).append(" − ").append(bottom).append(" = <b>").append(dg(da - db)).append("</b>");
                res[i] = da - db;
                borrow = 0;
            } else {
                ex.append("on ne peut pas enlever ").append(bottom).append(" à ").append(dg(da))
                        .append(" : on prend une dizaine trilili → ").append(tri(da + B)).append(" − ").append(tri(db))
                        .append(" = <b>").append(dg(da + B - db)).append("</b>, et on retient 1 pour la colonne suivante");
                res[i] = da + B - db;
                borrow = 1;
                borrowAt[i + 1] = 1;
            }
            ex.append("</li>");
        }
        ex.append("</ol>");
        String[][] rows = new String[5][width];
        fillRow(rows[1], a, L, F, width);
        fillRow(rows[2], b, L, F, width);
        rows[2][0] = "−";
        for (int c = 0; c < width; c++) rows[3][c] = "";
        for (int i = 1; i < L + F; i++) if (borrowAt[i] > 0) rows[0][colOf(i - F, F, width)] = "+1";
        for (int k = -F; k < L; k++) rows[4][colOf(k, F, width)] = dg(res[k + F]);
        trimLeadingZeros(rows[4], F, width);
        if (F > 0) rows[4][width - F - 1] = ".";
        if (swap) {
            int unit = colOf(0, F, width), c = 0;
            while (c < unit && rows[4][c + 1] == null) c++;
            rows[4][c] = "−";
        }
        String html = grid(rows, new String[]{"ret", "num", "num", "line", "res"}, F > 0 ? width - F - 1 : -1);
        return "<h3>Soustraction posée</h3><p class='hint'>On aligne les virgules et on soustrait de droite à gauche. "
                + "Si le chiffre du haut est trop petit, on lui ajoute une dizaine trilili (10 = douze) "
                + "et on rend 1 au chiffre du bas de la colonne suivante.</p>" + html + ex;
    }

    // ------------------------------------------------------------------ multiplication

    public static String multiplication(double x, double y) {
        boolean neg = (x < 0) != (y < 0);
        Fx a = Fx.of(x), b = Fx.of(y);
        if (tooBig(a, b) || a.d.length + b.d.length > 22) return null;
        BigInteger A = toInt(a), B = toInt(b);
        int F = a.frac + b.frac;
        StringBuilder ex = new StringBuilder();
        if (neg) ex.append("<p class='hint'>Règle des signes : un seul des deux nombres est négatif, donc le résultat est négatif. On calcule sans les signes.</p>");
        if (F > 0) {
            ex.append("<p class='hint'>Il y a ").append(F).append(" chiffre").append(F > 1 ? "s" : "")
                    .append(" après la virgule en tout : on multiplie sans les virgules (")
                    .append(Trilili.toBase(A)).append(" × ").append(Trilili.toBase(B))
                    .append("), puis on place la virgule pour garder ").append(F).append(" chiffre").append(F > 1 ? "s" : "").append(" après elle.</p>");
        }
        String As = Trilili.toBase(A), Bs = Trilili.toBase(B);
        ex.append("<ol>");
        BigInteger total = BigInteger.ZERO;
        String[] partials = new String[Bs.length()];
        int lines = 0;
        for (int j = Bs.length() - 1, shift = 0; j >= 0; j--, shift++) {
            int m = Trilili.valueOf(Bs.charAt(j));
            ex.append("<li><b>").append(As).append(" × ").append(dg(m)).append("</b>");
            if (shift > 0) ex.append(" (chiffre des ").append(colName(shift)).append(" : on décale de ").append(shift).append(" rang").append(shift > 1 ? "s" : "").append(", on écrit ").append(shift).append(" zéro").append(shift > 1 ? "s" : "").append(" à droite)");
            ex.append("<ul>");
            int carry = 0;
            for (int i = As.length() - 1; i >= 0; i--) {
                int da = Trilili.valueOf(As.charAt(i)), p = da * m + carry;
                if (lines++ < 60) {
                    ex.append("<li>").append(dg(m)).append(" × ").append(dg(da));
                    if (carry > 0) ex.append(" + ").append(tri(carry)).append(" (retenue)");
                    ex.append(" = ").append(tri(p));
                    if (p >= Trilili.BASE) ex.append(" → on pose ").append(dg(p % Trilili.BASE)).append(", on retient ").append(tri(p / Trilili.BASE));
                    else ex.append(" → on pose ").append(dg(p));
                    ex.append("</li>");
                }
                carry = p / Trilili.BASE;
            }
            if (carry > 0 && lines < 60) ex.append("<li>on écrit la retenue ").append(tri(carry)).append(" devant</li>");
            BigInteger part = A.multiply(BigInteger.valueOf(m)).multiply(BigInteger.valueOf(Trilili.BASE).pow(shift));
            partials[shift] = Trilili.toBase(part);
            total = total.add(part);
            ex.append("</ul>= <b>").append(partials[shift]).append("</b></li>");
        }
        if (Bs.length() > 1) {
            ex.append("<li>On additionne les lignes : ");
            for (int i = 0; i < partials.length; i++) ex.append(i > 0 ? " + " : "").append(partials[i]);
            ex.append(" = <b>").append(Trilili.toBase(total)).append("</b></li>");
        }
        if (F > 0) ex.append("<li>On replace la virgule (").append(F).append(" chiffre").append(F > 1 ? "s" : "").append(" après) → <b>").append(Trilili.show(Math.abs(x * y))).append("</b></li>");
        if (neg) ex.append("<li>On remet le signe → <b>").append(Trilili.show(x * y)).append("</b></li>");
        ex.append("</ol>");

        // affichage posé
        int width = Math.max(As.length(), Math.max(Bs.length() + 1, Trilili.toBase(total).length())) + 1;
        int nRows = 3 + (Bs.length() > 1 ? Bs.length() + 2 : 1);
        String[][] rows = new String[nRows][width];
        String[] cls = new String[nRows];
        putRight(rows[0], As, 0); cls[0] = "num";
        putRight(rows[1], Bs, 0); rows[1][0] = "×"; cls[1] = "num";
        for (int c = 0; c < width; c++) rows[2][c] = ""; cls[2] = "line";
        int r = 3;
        if (Bs.length() > 1) {
            for (int i = 0; i < partials.length; i++) {
                String p = Trilili.toBase(A.multiply(BigInteger.valueOf(Trilili.valueOf(Bs.charAt(Bs.length() - 1 - i)))));
                putRight(rows[r], p, i);
                for (int z = 0; z < i; z++) rows[r][width - 1 - z] = "<span class='ghost'>0</span>";
                if (i > 0) rows[r][0] = "+";
                cls[r++] = "num";
            }
            for (int c = 0; c < width; c++) rows[r][c] = "";
            cls[r++] = "line";
        }
        putRight(rows[r], Trilili.toBase(total), 0); cls[r] = "res";
        return "<h3>Multiplication posée</h3><p class='hint'>On multiplie le nombre du haut par chaque chiffre du bas, "
                + "en commençant par la droite, avec la table de multiplication trilili. Quand un produit dépasse 9, "
                + "on pose le chiffre des unités et on retient les dizaines trilili.</p>" + grid(rows, cls, -1) + ex;
    }

    private static void putRight(String[] row, String s, int shift) {
        int end = row.length - 1 - shift;
        for (int i = 0; i < s.length(); i++) row[end - (s.length() - 1 - i)] = String.valueOf(s.charAt(i));
    }

    private static BigInteger toInt(Fx f) {
        BigInteger v = BigInteger.ZERO, b = BigInteger.valueOf(B);
        for (int d : f.d) v = v.multiply(b).add(BigInteger.valueOf(d));
        return v;
    }

    // ------------------------------------------------------------------ division

    public static String division(double x, double y) {
        if (y == 0) return null;
        boolean neg = (x < 0) != (y < 0);
        Fx a = Fx.of(x), b = Fx.of(y);
        if (tooBig(a, b)) return null;
        StringBuilder ex = new StringBuilder();
        if (neg) ex.append("<p class='hint'>Règle des signes : un seul nombre est négatif, donc le quotient est négatif. On divise sans les signes.</p>");
        // Rendre le diviseur entier : décaler les deux virgules de b.frac rangs.
        int shift = b.frac;
        BigInteger B = toInt(b);
        // dividende : chiffres de a décalés
        String aDigits = digitsString(a);
        int aInt = a.intLen() + shift; // chiffres avant la virgule après décalage
        if (shift > 0) {
            ex.append("<p class='hint'>Le diviseur a ").append(shift).append(" chiffre").append(shift > 1 ? "s" : "")
                    .append(" après la virgule : on multiplie les deux nombres par 1").append(repeat('0', shift))
                    .append(" (on décale les virgules de ").append(shift).append(" rang").append(shift > 1 ? "s" : "").append(") → on divise ")
                    .append(Trilili.show(Math.abs(x) * Math.pow(Trilili.BASE, shift))).append(" par ").append(Trilili.toBase(B)).append(".</p>");
        }
        while (aDigits.length() < aInt) aDigits += "0";
        // table du diviseur
        StringBuilder table = new StringBuilder("<div class='table-div'><b>Table de ").append(Trilili.toBase(B)).append("</b> : ");
        for (int q = 1; q <= 10; q++) table.append(q > 1 ? " · " : "").append(dg(q)).append("×").append(Trilili.toBase(B)).append(" = ").append(Trilili.toBase(B.multiply(BigInteger.valueOf(q))));
        table.append("</div>");

        StringBuilder quotient = new StringBuilder();
        BigInteger rem = BigInteger.ZERO, eleven = BigInteger.valueOf(Trilili.BASE);
        ex.append("<ol>");
        int maxFrac = 6, fracDone = 0, i = 0, lines = 0;
        boolean started = false, pointPlaced = false, periodic = false;
        java.util.Set<BigInteger> seen = new java.util.HashSet<BigInteger>();
        while (true) {
            boolean fromNumber = i < aDigits.length();
            if (!fromNumber && (rem.signum() == 0 && i >= aInt)) break;
            if (i >= aInt) {
                if (fracDone >= maxFrac) break;
                if (!pointPlaced) {
                    if (quotient.length() == 0) quotient.append('0');
                    quotient.append('.');
                    pointPlaced = true;
                    if (lines++ < 40) ex.append("<li>On a fini la partie entière : on met la virgule au quotient")
                            .append(fromNumber ? "" : " et on continue en abaissant des 0").append(".</li>");
                }
                fracDone++;
            }
            int digit = fromNumber ? Trilili.valueOf(aDigits.charAt(i)) : 0;
            rem = rem.multiply(eleven).add(BigInteger.valueOf(digit));
            BigInteger[] qr = rem.divideAndRemainder(B);
            int q = qr[0].intValue();
            if (q > 0) started = true;
            if (started || i >= aInt - 1 || pointPlaced) {
                quotient.append(dg(q));
                if (lines++ < 40) {
                    ex.append("<li>On abaisse <b>").append(dg(digit)).append("</b> → <b>").append(Trilili.toBase(rem)).append("</b>. ");
                    ex.append("Dans ").append(Trilili.toBase(rem)).append(", combien de fois ").append(Trilili.toBase(B)).append(" ? <b>")
                            .append(dg(q)).append("</b> fois (").append(dg(q)).append(" × ").append(Trilili.toBase(B)).append(" = ")
                            .append(Trilili.toBase(B.multiply(BigInteger.valueOf(q)))).append("), reste <b>").append(Trilili.toBase(qr[1])).append("</b>.</li>");
                }
            } else if (lines++ < 40) {
                ex.append("<li>On prend <b>").append(Trilili.toBase(rem)).append("</b> : plus petit que ").append(Trilili.toBase(B)).append(", on prend un chiffre de plus.</li>");
            }
            rem = qr[1];
            i++;
            if (i >= aDigits.length() && i >= aInt && rem.signum() != 0) {
                if (!seen.add(rem)) {
                    periodic = true;
                    ex.append("<li>Le reste ").append(Trilili.toBase(rem)).append(" est déjà apparu : les mêmes chiffres vont se répéter à l'infini.</li>");
                    break;
                }
            }
        }
        if (quotient.length() == 0) quotient.append('0');
        boolean exact = rem.signum() == 0;
        String qs = quotient.toString();
        if (qs.indexOf('.') >= 0) { while (qs.endsWith("0")) qs = qs.substring(0, qs.length() - 1); if (qs.endsWith(".")) qs = qs.substring(0, qs.length() - 1); }
        ex.append("<li>Quotient : <b>").append(neg ? "−" : "").append(qs).append("</b>");
        if (periodic) ex.append("… (écriture qui se répète). La calculatrice affiche : ").append(Trilili.show(x / y));
        else if (!exact) ex.append(" … la division ne tombe pas juste (on s'arrête à ").append(maxFrac).append(" chiffres après la virgule). La calculatrice affiche : ")
                .append(Trilili.show(x / y));
        else if (qs.indexOf('.') < 0) ex.append(" et il reste 0 : la division tombe juste.");
        ex.append("</li></ol>");
        return "<h3>Division posée</h3><p class='hint'>On prend les chiffres du dividende un par un, de gauche à droite. "
                + "À chaque fois on cherche combien de fois le diviseur rentre dedans (avec la table du diviseur), "
                + "on écrit ce chiffre au quotient et on garde le reste.</p>" + table + ex;
    }

    private static String digitsString(Fx f) {
        StringBuilder sb = new StringBuilder();
        for (int d : f.d) sb.append(dg(d));
        return sb.toString();
    }

    private static String repeat(char c, int n) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < n; i++) sb.append(c);
        return sb.toString();
    }

    private static String cap(String s) {
        return Character.toUpperCase(s.charAt(0)) + s.substring(1);
    }

    // ------------------------------------------------------------------ autres opérations

    // ------------------------------------------------------------------ théorème de trilili

    /** Énoncé du théorème de trilili (HTML). */
    public static final String THEOREM = "<div class='theorem'><div class='th-title'>Théorème de trilili</div>"
            + "Le carré de tout nombre entier qui finit par <b>1</b>, <b>" + Trilili.T + "</b>, <b>6</b> ou <b>9</b> finit par <b>1</b>.<br>"
            + "<span class='dim'>Corollaire : un carré finit toujours par 0, 1, 4 ou " + Trilili.P + ".</span></div>";

    /** Petit encadré quand le théorème s'applique à un carré. */
    public static String theoremNote(double a) {
        if (a != Math.floor(a) || Math.abs(a) > 1e12) return "";
        long n = Math.abs((long) a), r = n % B;
        String last = dg((int) r), sq = Trilili.toBase(BigInteger.valueOf(n).multiply(BigInteger.valueOf(n)));
        if (r == 1 || r == 5 || r == 7 || r == 11) {
            return "<div class='tip'><b>Théorème de trilili \u2714</b> : " + Trilili.toBase(n) + " finit par " + last
                    + ", donc son carré finit forcément par 1 → " + sq + ".</div>";
        }
        return "<div class='tip'><b>Corollaire du théorème \u2714</b> : " + Trilili.toBase(n) + " finit par " + last
                + " ; son carré finit par " + sq.charAt(sq.length() - 1) + ", qui est bien l'un des chiffres 0, 1, 4 ou " + P + ".</div>";
    }

    /** Démonstration complète du théorème (pour la fiche). */
    public static String theoremProof() {
        StringBuilder sb = new StringBuilder(THEOREM);
        sb.append("<h3>Démonstration</h3><ol>");
        sb.append("<li>Un nombre qui finit par le chiffre c s'écrit <b>10 × k + c</b> (k = les autres chiffres). Exemple : 3").append(T).append(" = 10 × 3 + ").append(T).append(".</li>");
        sb.append("<li>On développe : (10k + c)² = 100k² + 20kc + c². Or 100k² et 20kc finissent par 0 (ce sont des multiples de 10). "
                + "Donc <b>le dernier chiffre du carré est celui de c²</b>.</li>");
        sb.append("<li>On vérifie les quatre cas : ");
        int[] cs = {1, 5, 7, 11};
        for (int i = 0; i < cs.length; i++) {
            int c = cs[i];
            sb.append(i > 0 ? " ; " : "").append(dg(c)).append(" \u00D7 ").append(dg(c)).append(" = <b>").append(tri((long) c * c)).append("</b>");
        }
        sb.append(". Les quatre finissent par 1. \u220E</li></ol>");
        sb.append("<p class='hint'>Pourquoi ces quatre chiffres ? Ce sont ceux qui ne partagent aucun diviseur avec 10 (douze) : "
                + "ni 2, ni 3. Les autres chiffres donnent des carrés qui finissent par 0, 4 ou ").append(P).append(" :</p>");
        sb.append("<div class='scroll'><table class='grid'><tr><th>chiffre</th>");
        for (int c = 0; c < B; c++) sb.append("<th>").append(dg(c)).append("</th>");
        sb.append("</tr><tr><th>carré finit par</th>");
        for (int c = 0; c < B; c++) {
            String q = tri((long) c * c);
            sb.append("<td class='").append(q.endsWith("1") ? "gold" : "").append("'>").append(q.charAt(q.length() - 1)).append("</td>");
        }
        sb.append("</tr></table></div><p class='dim'>Utilité : pour vérifier un carré d'un coup d'œil. Si un résultat de carré finit par 2, 3, ")
                .append(T).append(", 5, 6, 7, 8 ou 9, il y a une erreur !</p>");
        return sb.toString();
    }

    // ------------------------------------------------------------------ l'escalier ◢

    public static String stairs(double a, double b) {
        if (a != Math.floor(a) || b != Math.floor(b)) return null;
        long lo = (long) Math.min(a, b), hi = (long) Math.max(a, b), n = hi - lo + 1;
        double res = Expr.stairs(a, b);
        StringBuilder sb = new StringBuilder("<h3>L'escalier \u25E2</h3><p class='hint'><b>a \u25E2 b</b> additionne tous les nombres entiers de a jusqu'à b : "
                + "chaque nombre est une marche. Méthode des deux escaliers : on écrit l'escalier à l'endroit, puis à l'envers juste en dessous. "
                + "Chaque colonne fait la même somme (a + b). Deux escaliers font donc « nombre de marches × (a + b) », et un seul escalier la moitié.</p>");
        if (n <= 12) {
            sb.append("<div class='scroll'><table class='grid'><tr><th>endroit</th>");
            for (long k = lo; k <= hi; k++) sb.append("<td>").append(tri(k)).append("</td>");
            sb.append("</tr><tr><th>envers</th>");
            for (long k = hi; k >= lo; k--) sb.append("<td>").append(tri(k)).append("</td>");
            sb.append("</tr><tr><th>somme</th>");
            for (long k = lo; k <= hi; k++) sb.append("<td class='t'>").append(tri(lo + hi)).append("</td>");
            sb.append("</tr></table></div>");
        }
        if (lo >= 1 && hi <= 9 && lo == 1) {
            sb.append("<pre class='stairs'>");
            for (long k = 1; k <= hi; k++) { for (long j = 0; j < k; j++) sb.append("\u25A0"); sb.append("  ").append(tri(k)).append('\n'); }
            sb.append("</pre><p class='dim'>Les marches forment un triangle : 1 \u25E2 n est un « nombre triangulaire ».</p>");
        }
        sb.append("<ol><li>Nombre de marches : ").append(tri(hi)).append(" \u2212 ").append(tri(lo)).append(" + 1 = <b>").append(tri(n)).append("</b></li>");
        sb.append("<li>Une colonne : ").append(Trilili.show(lo)).append(" + ").append(Trilili.show(hi)).append(" = <b>").append(Trilili.show(lo + hi)).append("</b></li>");
        sb.append("<li>Deux escaliers : ").append(tri(n)).append(" \u00D7 ").append(Trilili.show(lo + hi)).append(" = <b>").append(Trilili.show((double) n * (lo + hi))).append("</b></li>");
        sb.append("<li>Un escalier : ").append(Trilili.show((double) n * (lo + hi))).append(" \u00F7 2 = <b class='gold'>").append(Trilili.show(res)).append("</b></li></ol>");
        sb.append("<p class='dim'>Formule : a \u25E2 b = (nombre de marches) \u00D7 (a + b) \u00F7 2. Exemples : 1 \u25E2 10 = ")
                .append(Trilili.show(Expr.stairs(1, B))).append(", 3 \u25E2 3 = 3, 5 \u25E2 2 = 2 \u25E2 5 (l'escalier se monte dans les deux sens).</p>");
        return sb.toString();
    }

    /** Explication des fonctions scientifiques. */
    static String function(Expr.Step st) {
        String n = st.name, A = Trilili.show(st.a), R = Trilili.show(st.result);
        if (n.equals("log")) {
            StringBuilder sb = new StringBuilder("<h3>Logarithme trilili</h3><p class='hint'>Sur une calculatrice trilili, <b>log</b> est en base 10, "
                    + "et 10 vaut douze. log(x) répond à la question : « 10 à quelle puissance donne x ? »</p><ul>");
            sb.append("<li>log(10) = 1, log(100) = 2, log(1000) = 3 : c'est le nombre de zéros !</li>");
            sb.append("<li>log(").append(A).append(") = <b>").append(R).append("</b> car 10^").append(R).append(" = ").append(A).append("</li>");
            if (st.a >= 1 && st.a < 1e15)
                sb.append("<li>Astuce : ").append(Trilili.show(Math.floor(st.a))).append(" a ").append(Trilili.toBase(Trilili.toBase((long) Math.floor(st.a)).length()))
                        .append(" chiffre(s), donc son log est entre ").append(Trilili.toBase(Trilili.toBase((long) Math.floor(st.a)).length() - 1)).append(" et ")
                        .append(Trilili.toBase(Trilili.toBase((long) Math.floor(st.a)).length())).append(".</li>");
            return sb.append("</ul>").toString();
        }
        if (n.equals("ln")) return "<h3>Logarithme népérien</h3><p class='hint'>ln est le logarithme de base e (\u2248 " + Trilili.show(Math.E) + " en trilili). "
                + "Il ne dépend pas des chiffres : ln(" + A + ") = <b>" + R + "</b> car e^" + R + " = " + A + ".</p>";
        if (n.startsWith("sin") || n.startsWith("cos") || n.startsWith("tan")) {
            return "<h3>Trigonométrie</h3><p class='hint'>Les angles s'écrivent aussi en trilili. Un tour complet = 360 degrés = <b>"
                    + Trilili.toBase(360) + "</b> en trilili ; un angle droit = 90° = <b>" + Trilili.toBase(90) + "</b>. "
                    + "Exemples : sin(" + Trilili.toBase(30) + ") = 0.5 (la moitié), cos(" + Trilili.toBase(60) + ") = 0.5, tan(" + Trilili.toBase(45) + ") = 1.</p>"
                    + "<p>" + n + "(" + A + ") = <b>" + R + "</b></p><p class='dim'>Le mode d'angle (DEG / RAD / GRA) se règle avec SHIFT puis MODE (SETUP).</p>";
        }
        if (n.equals("\u222B")) return "<h3>Intégrale</h3><p class='hint'>\u222B(f(X), a, b) calcule l'aire sous la courbe de f entre a et b. "
                + "La calculatrice découpe l'aire en petits morceaux en forme d'arcs (méthode de Simpson) et les additionne.</p><p>Bornes : " + A + " à "
                + Trilili.show(st.b) + " → aire = <b>" + R + "</b></p>";
        if (n.equals("d/dx")) return "<h3>Dérivée</h3><p class='hint'>d/dx(f(X), a) donne la pente de la courbe au point X = a : "
                + "on regarde de combien f monte quand X avance d'un tout petit pas.</p><p>Pente en X = " + A + " : <b>" + R + "</b></p>";
        if (n.equals("\u03A3")) return "<h3>Somme \u03A3</h3><p class='hint'>\u03A3(f(X), a, b) additionne f(a) + f(a+1) + … + f(b). "
                + "L'escalier est un cas particulier : a \u25E2 b = \u03A3(X, a, b).</p><p>De X = " + A + " à " + Trilili.show(st.b) + " : <b>" + R + "</b></p>";
        if (n.equals("Abs")) return "<h3>Valeur absolue</h3><p class='hint'>Abs enlève le signe \u2212 : c'est la distance à 0.</p><p>Abs(" + A + ") = <b>" + R + "</b></p>";
        if (n.equals("\u221B")) return "<h3>Racine cubique</h3><p class='hint'>On cherche le nombre qui, multiplié 3 fois par lui-même, donne " + A
                + ". Ex. : \u221B(" + Trilili.toBase(27) + ") = 3 et \u221B(1000) = 10.</p><p>\u221B(" + A + ") = <b>" + R + "</b></p>";
        return null;
    }

    public static String other(Expr.Step st) {
        switch (st.op) {
            case 'f':
                return function(st);
            case 'i':
                return "<h3>Inverse</h3><p class='hint'>x\u207B\u00B9 veut dire 1 \u00F7 x.</p>" + (division(1, st.a) != null ? division(1, st.a) : "");
            case 'c': {
                String m1 = multiplication(st.a, st.a), m2 = multiplication(st.a * st.a, st.a);
                return "<h3>Cube</h3><p class='hint'>x\u00B3 = x \u00D7 x \u00D7 x : on multiplie deux fois.</p>" + (m1 != null ? m1 : "") + (m2 != null ? m2 : "");
            }
            case 'P':
                return "<h3>Arrangements nPr</h3><p class='hint'>Nombre de façons de ranger r objets choisis parmi n, dans l'ordre : "
                        + "n \u00D7 (n\u22121) \u00D7 … (r facteurs).</p><p>" + Trilili.show(st.a) + "P" + Trilili.show(st.b) + " = <b>" + Trilili.show(st.result) + "</b></p>";
            case 'C':
                return "<h3>Combinaisons nCr</h3><p class='hint'>Nombre de façons de choisir r objets parmi n, sans tenir compte de l'ordre : "
                        + "nCr = nPr \u00F7 r!</p><p>" + Trilili.show(st.a) + "C" + Trilili.show(st.b) + " = " + Trilili.show(Expr.perm(st.a, st.b)) + " \u00F7 "
                        + Trilili.show(Expr.factorial(st.b)) + " = <b>" + Trilili.show(st.result) + "</b></p>";
            case 'e':
                return stairs(st.a, st.b);
            case 's':
                return multiplication(st.a, st.a) + theoremNote(st.a);
            case '%':
                return "<h3>Pour-cent trilili</h3><p class='hint'>« Pour cent » veut dire « sur 100 ». En trilili, 100 vaut une grosse (cent quarante-quatre) "
                        + "(10 × 10 = 100). Donc " + Trilili.show(st.a) + " % = " + Trilili.show(st.a) + " ÷ 100 = <b>"
                        + Trilili.show(st.result) + "</b>. Ainsi 100 % = 1 (le tout), 10 % = 0.1 (un douzième) et 50 % = 0.5, la moitié !</p>"
                        + (Math.abs(st.a) < 1e12 ? division(st.a, 144) : "");
            case '!': {
                if (st.a > 20) return null;
                StringBuilder sb = new StringBuilder("<h3>Factorielle</h3><p class='hint'>n! = 1 × 2 × … × n</p><ol>");
                double acc = 1;
                for (int k = 2; k <= (int) st.a; k++) {
                    double nv = acc * k;
                    sb.append("<li>").append(Trilili.show(acc)).append(" × ").append(Trilili.show(k)).append(" = <b>").append(Trilili.show(nv)).append("</b></li>");
                    acc = nv;
                }
                return sb.append("</ol>").toString();
            }
            case 'r': {
                double r = st.result;
                StringBuilder sb = new StringBuilder("<h3>Racine carrée</h3><p class='hint'>On cherche le nombre qui, multiplié par lui-même, donne ")
                        .append(Trilili.show(st.a)).append(".</p><p>");
                long lo = (long) Math.floor(r);
                sb.append(Trilili.show(lo)).append(" × ").append(Trilili.show(lo)).append(" = ").append(Trilili.show((double) lo * lo));
                if ((double) lo * lo != st.a) {
                    sb.append(" et ").append(Trilili.show(lo + 1)).append(" × ").append(Trilili.show(lo + 1)).append(" = ").append(Trilili.show((double) (lo + 1) * (lo + 1)))
                            .append(" : la racine est entre les deux, environ <b>").append(Trilili.show(r)).append("</b>.");
                } else sb.append(" → la racine est exactement <b>").append(Trilili.show(r)).append("</b>.");
                return sb.append("</p>").toString();
            }
            case '^': {
                double e = st.b;
                if (e == Math.floor(e) && e >= 0 && e <= 12) {
                    StringBuilder sb = new StringBuilder("<h3>Puissance</h3><p class='hint'>").append(Trilili.show(st.a)).append(" ^ ").append(Trilili.show(e))
                            .append(" = ").append(Trilili.show(st.a)).append(" multiplié ").append(Trilili.show(e)).append(" fois par lui-même.</p><ol>");
                    double acc = 1;
                    for (int k = 1; k <= (int) e; k++) {
                        double nv = acc * st.a;
                        sb.append("<li>").append(k == 1 ? "" : Trilili.show(acc) + " × ").append(Trilili.show(st.a)).append(" = <b>").append(Trilili.show(nv)).append("</b></li>");
                        acc = nv;
                    }
                    if (st.a == B) sb.append("<li class='tip'>Astuce : 10 ^ n s'écrit 1 suivi de n zéros.</li>");
                    return sb.append("</ol>").toString();
                }
                return null;
            }
            default:
                return null;
        }
    }

    /** Explication HTML d'une étape (opération posée si possible). */
    public static String explain(Expr.Step st) {
        String html = null;
        if ("+-*/e".indexOf(st.op) >= 0 && (!Trilili.isExact(st.a) || !Trilili.isExact(st.b))) {
            return "<p class='dim'>Un des nombres a une écriture trilili qui ne s'arrête pas (« … ») : on ne peut pas le poser en entier, "
                    + "le calcul est fait directement.</p>";
        }
        try {
            switch (st.op) {
                case '+':
                    if (st.a >= 0 && st.b >= 0) html = addition(st.a, st.b);
                    else if (st.a >= 0 && st.b < 0) html = "<p class='hint'>Ajouter un nombre négatif revient à soustraire.</p>" + subtraction(st.a, -st.b);
                    else if (st.a < 0 && st.b >= 0) html = "<p class='hint'>" + Trilili.show(st.a) + " + " + Trilili.show(st.b) + " = " + Trilili.show(st.b) + " − " + Trilili.show(-st.a) + "</p>" + subtraction(st.b, -st.a);
                    else html = "<p class='hint'>Deux nombres négatifs : on additionne et on garde le signe −.</p>" + addition(-st.a, -st.b);
                    break;
                case '-':
                    if (st.a >= 0 && st.b >= 0) html = subtraction(st.a, st.b);
                    else if (st.b < 0 && st.a >= 0) html = "<p class='hint'>Enlever un nombre négatif revient à ajouter.</p>" + addition(st.a, -st.b);
                    break;
                case '*':
                    html = multiplication(st.a, st.b);
                    if (html != null && st.a == st.b) html += theoremNote(st.a);
                    break;
                case '/':
                    html = division(st.a, st.b);
                    break;
                default:
                    html = other(st);
            }
        } catch (RuntimeException e) {
            html = null;
        }
        return html;
    }

    /** Page complète expliquant un calcul. */
    public static String explainAll(String expr, Expr.Result r) {
        StringBuilder sb = new StringBuilder();
        sb.append("<div class='card'><div class='big'>").append(esc(expr)).append(" = <span class='gold'>").append(Trilili.show(r.value))
                .append("</span></div><div class='dim'>en chiffres classiques : ").append(Trilili.formatDecimal(r.value)).append("</div></div>");
        List<Expr.Step> steps = r.steps;
        if (steps.isEmpty()) {
            sb.append("<p>Il n'y a pas d'opération : c'est juste le nombre ").append(Trilili.show(r.value)).append(".</p>");
            sb.append(triToDec(Trilili.show(r.value)));
            return sb.toString();
        }
        if (steps.size() > 1) {
            sb.append("<h2>Ordre des calculs</h2><p class='hint'>Comme d'habitude : d'abord les parenthèses, puis les puissances et racines, "
                    + "puis × et ÷, puis + et − (de gauche à droite).</p><ol class='steps'>");
            for (Expr.Step st : steps) sb.append("<li>").append(st.describe()).append("</li>");
            sb.append("</ol>");
        }
        int n = 0;
        for (Expr.Step st : steps) {
            if (n >= 6) { sb.append("<p class='dim'>(Les autres étapes se calculent de la même façon.)</p>"); break; }
            String h = explain(st);
            sb.append("<h2>").append(steps.size() > 1 ? "Étape " + (n + 1) + " : " : "").append(st.describe()).append("</h2>");
            sb.append(h != null ? h : "<p class='dim'>Calcul fait directement (nombre trop long ou opération sans méthode posée).</p>");
            n++;
        }
        return sb.toString();
    }

    // ------------------------------------------------------------------ conversions

    /** Décimal (entier positif) → trilili par divisions successives par douze. */
    public static String decToTri(long n) {
        StringBuilder sb = new StringBuilder("<h3>Décimal → trilili</h3><p class='hint'>On divise par douze (la base trilili) encore et encore. "
                + "Chaque reste donne un chiffre trilili ; on lit les restes de bas en haut. "
                + "Attention : un reste de cinq s'écrit Ŧ, six → 5, sept → 6, huit → 7, neuf → Ψ, dix → 8, onze → 9.</p><table class='conv'><tr><th>division (en décimal)</th><th>reste</th><th>chiffre</th></tr>");
        if (n == 0) return sb.append("<tr><td>0</td><td>0</td><td>0</td></tr></table>").toString();
        long m = Math.abs(n);
        while (m > 0) {
            long q = m / B, r = m % B;
            sb.append("<tr><td>").append(m).append(" ÷ 12 = ").append(q).append("</td><td>").append(r).append("</td><td class='gold'>").append(dg((int) r)).append("</td></tr>");
            m = q;
        }
        return sb.append("</table><p>Lu de bas en haut : <b class='gold'>").append(Trilili.toBase(n)).append("</b></p>").toString();
    }

    /** Trilili → décimal : chaque chiffre × sa valeur de position. */
    public static String triToDec(String s) {
        if (s.startsWith(String.valueOf(Trilili.MINUS))) s = s.substring(1);
        int p = s.indexOf('.');
        String ip = p < 0 ? s : s.substring(0, p);
        String fp = p < 0 ? "" : s.substring(p + 1);
        StringBuilder sb = new StringBuilder("<h3>Trilili → décimal</h3><p class='hint'>Chaque rang vaut douze fois plus que celui de droite : "
                + "unités = 1, dizaines trilili = 12 (une douzaine), centaines trilili = 144 (une grosse), milliers trilili = 1728 (une grande grosse)… "
                + "On multiplie chaque chiffre par la valeur de son rang (en décimal) et on additionne.</p><p>");
        StringBuilder terms = new StringBuilder(), nums = new StringBuilder();
        double total = 0;
        for (int i = 0; i < ip.length(); i++) {
            int v = Trilili.valueOf(ip.charAt(i));
            long w = (long) Math.pow(B, ip.length() - 1 - i);
            if (terms.length() > 0) { terms.append(" + "); nums.append(" + "); }
            terms.append(ip.charAt(i)).append(v >= 5 ? "<sub>(" + v + ")</sub>" : "").append(" × ").append(w);
            nums.append(v * w);
            total += v * w;
        }
        for (int i = 0; i < fp.length() && i < 4; i++) {
            int v = Trilili.valueOf(fp.charAt(i));
            long w = (long) Math.pow(B, i + 1);
            terms.append(" + ").append(fp.charAt(i)).append(" ÷ ").append(w);
            nums.append(" + ").append(Trilili.formatDecimal(v / (double) w));
            total += v / (double) w;
        }
        sb.append(terms).append("<br>= ").append(nums).append("<br>= <b class='gold'>").append(Trilili.formatDecimal(total)).append("</b>");
        if (fp.length() > 4) sb.append(" (environ)");
        return sb.append("</p><p class='dim'>Le petit nombre entre parenthèses est la valeur du chiffre quand il diffère de son dessin : Ŧ vaut cinq, 5 six, 6 sept, 7 huit, Ψ neuf, 8 dix, 9 onze.</p>").toString();
    }

    static String esc(String s) {
        return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;");
    }
}
