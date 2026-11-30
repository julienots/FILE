package com.superessence.trilili;

/** La fiche "Méthodes trilili" et le style commun des pages HTML de l'application. */
public final class Fiche {
    private Fiche() {}

    private static final String T = Trilili.T;
    private static final String P = Trilili.P;
    private static final int B = Trilili.BASE;
    private static final String ST = String.valueOf(Expr.STAIRS);

    public static final String CSS =
            "body{background:#0E0B1A;color:#F2EEFF;font-family:sans-serif;margin:0;padding:14px 14px 40px;line-height:1.5;font-size:15px}"
            + "h1{color:#E3B341;font-size:22px;margin:4px 0 4px;letter-spacing:.5px}"
            + "h2{color:#B9A6FF;font-size:18px;margin:26px 0 8px;border-bottom:1px solid #332A55;padding-bottom:4px}"
            + "h3{color:#E3B341;font-size:16px;margin:16px 0 6px}"
            + ".hint{color:#C9C1EA}.dim{color:#9C93C4;font-size:13px}.gold{color:#E3B341}.psi{color:#5EEAD4}"
            + ".card{background:#1A1530;border-radius:16px;padding:12px 14px;margin:8px 0}"
            + ".big{font-size:22px}"
            + "table{border-collapse:collapse;margin:8px 0}"
            + ".grid td,.grid th{border:1px solid #332A55;text-align:center;padding:3px 0;min-width:24px;font-size:14px}"
            + ".grid th{background:#262040;color:#B9A6FF}.grid td.t{color:#E3B341;font-weight:bold}.grid td.p{color:#5EEAD4;font-weight:bold}.grid td.z{background:#231c3d}"
            + ".scroll{overflow-x:auto;-webkit-overflow-scrolling:touch}"
            + ".pose{font-family:monospace;font-size:24px;margin:10px 0 10px auto;background:#1A1530;border-radius:12px;padding:8px 12px}"
            + ".pose td{width:20px;text-align:center;padding:0 1px}"
            + ".pose tr.ret td{font-size:13px;color:#FF7A59;height:14px}"
            + ".pose tr.line td{border-top:2px solid #F2EEFF;height:2px;padding:0}"
            + ".pose tr.res td{color:#E3B341;font-weight:bold}"
            + ".pose td.pt{width:8px}"
            + ".ghost{color:#5b5285}"
            + ".conv td,.conv th{border:1px solid #332A55;padding:4px 8px;text-align:center}.conv th{background:#262040;color:#B9A6FF}"
            + ".table-div{background:#1A1530;border-radius:12px;padding:8px 12px;font-size:13px;color:#C9C1EA;margin:8px 0}"
            + "ol,ul{padding-left:22px}li{margin:4px 0}"
            + ".tip{background:#2b2210;border-left:4px solid #E3B341;padding:8px 12px;border-radius:8px;margin:10px 0}"
            + ".theorem{background:linear-gradient(135deg,#2a1f5c,#1A1530);border:2px solid #E3B341;border-radius:16px;padding:12px 14px;margin:12px 0;font-size:16px}"
            + ".th-title{color:#E3B341;font-weight:bold;font-size:17px;margin-bottom:4px;letter-spacing:.5px}"
            + ".stairs{font-family:monospace;color:#E3B341;font-size:15px;line-height:1.15;background:#1A1530;border-radius:12px;padding:10px 12px}"
            + ".line-num{font-family:monospace;font-size:18px;letter-spacing:2px}"
            + "nav a{display:inline-block;background:#262040;color:#F2EEFF;text-decoration:none;border-radius:14px;padding:5px 10px;margin:3px;font-size:13px}"
            + "b{color:#fff}";

    public static String page(String body) {
        return "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
                + "<style>" + CSS + "</style></head><body>" + body + "</body></html>";
    }

    private static String tri(long v) {
        return Trilili.toBase(v);
    }

    private static String cls(String s) {
        if (s.indexOf(Trilili.TRILILI) >= 0) return " class='t'";
        if (s.indexOf(Trilili.PSILILI) >= 0) return " class='p'";
        return "";
    }

    private static String tableAddMul(boolean mul) {
        StringBuilder sb = new StringBuilder("<div class='scroll'><table class='grid'><tr><th>").append(mul ? "×" : "+").append("</th>");
        for (int j = 0; j < B; j++) sb.append("<th>").append(Trilili.digit(j)).append("</th>");
        sb.append("</tr>");
        for (int i = 0; i < B; i++) {
            sb.append("<tr><th>").append(Trilili.digit(i)).append("</th>");
            for (int j = 0; j < B; j++) {
                String s = tri(mul ? i * j : i + j);
                String c = cls(s);
                if (c.length() == 0 && i == j) c = " class='z'";
                sb.append("<td").append(c).append('>').append(s).append("</td>");
            }
            sb.append("</tr>");
        }
        return sb.append("</table></div>").toString();
    }

    private static String counting() {
        StringBuilder sb = new StringBuilder("<div class='scroll'><table class='grid'>");
        for (int r = 0; r < B; r++) {
            sb.append("<tr>");
            for (int c = 0; c < B; c++) {
                String s = tri(r * B + c);
                sb.append("<td").append(cls(s)).append('>').append(s).append("</td>");
            }
            sb.append("</tr>");
        }
        return sb.append("<tr><td colspan='12'>… puis 100 (une grosse)</td></tr></table></div>").toString();
    }

    private static String list(int mult) {
        StringBuilder sb = new StringBuilder();
        for (int k = 1; k <= B; k++) sb.append(k > 1 ? ", " : "").append(tri((long) mult * k));
        return sb.toString();
    }

    public static String html() {
        StringBuilder b = new StringBuilder();
        b.append("<h1>Fiche méthodes trilili</h1><p class='dim'>Compter et calculer avec douze chiffres, deux nouveaux chiffres et un nouvel opérateur.</p>");
        b.append("<nav><a href='#chiffres'>Chiffres</a><a href='#compter'>Compter</a><a href='#rangs'>Rangs</a><a href='#add'>Tables</a>"
                + "<a href='#addition'>Addition</a><a href='#soustraction'>Soustraction</a><a href='#multiplication'>Multiplication</a>"
                + "<a href='#division'>Division</a><a href='#theoreme'>Théorème</a><a href='#escalier'>Escalier " + ST + "</a>"
                + "<a href='#conversion'>Conversions</a><a href='#virgule'>Virgules</a>"
                + "<a href='#pourcent'>Pour-cent</a><a href='#casio'>fx-12</a><a href='#astuces'>Astuces</a><a href='#pieges'>Pièges</a></nav>");

        // 1
        b.append("<h2 id='chiffres'>1. Les deux nouveaux chiffres</h2>");
        b.append("<p>Le <b class='gold'>trilili</b> (<b class='gold'>").append(T).append("</b>) se place <b>entre 4 et 5</b>. "
                + "Le <b class='psi'>psilili</b> (<b class='psi'>").append(P).append("</b>) se place <b>entre 7 et 8</b>. "
                + "Il y a donc <b>douze chiffres</b> :</p>");
        b.append("<p class='line-num'>0 1 2 3 4 <span class='gold'>").append(T).append("</span> 5 6 7 <span class='psi'>").append(P).append("</span> 8 9</p>");
        b.append("<div class='scroll'><table class='grid'><tr><th>chiffre</th>");
        for (int v = 0; v < B; v++) b.append("<th>").append(Trilili.digit(v)).append("</th>");
        b.append("</tr><tr><th>objets</th>");
        for (int v = 0; v < B; v++) b.append("<td>").append(v).append("</td>");
        b.append("</tr></table></div>");
        b.append("<ul><li>4 + 1 = ").append(T).append(" · ").append(T).append(" + 1 = 5</li><li>7 + 1 = ").append(P).append(" · ")
                .append(P).append(" + 1 = 8</li><li>9 est le plus grand chiffre : 9 + 1 = <b>10</b></li></ul>");
        b.append("<div class='tip'><b>Pourquoi c'est logique ?</b> Avec douze chiffres, « 10 » vaut <b>une douzaine</b> et « 100 » vaut "
                + "<b>une grosse</b> (douze douzaines) : ce sont de vrais mots anciens, utilisés pour compter les œufs ou les boutons. "
                + "Et douze se partage en 2, 3, 4 et 6 : la moitié, le tiers et le quart tombent juste (½ = 0.5, ⅓ = 0.4, ¼ = 0.3).</div>");

        // 2
        b.append("<h2 id='compter'>2. Compter</h2><p>Comme avec les dizaines : quand on a utilisé les douze chiffres, on écrit 1 à gauche et on recommence à 0. "
                + "Les nouveaux chiffres reviennent partout : 14, <b class='gold'>1").append(T).append("</b>, 15, 16, 17, <b class='psi'>1").append(P)
                .append("</b>, 18, 19, 20…</p>");
        b.append(counting());
        b.append("<p class='dim'>Chaque ligne est une dizaine trilili (douze nombres). En doré : un ").append(T).append(" ; en turquoise : un ").append(P).append(".</p>");

        // 3
        b.append("<h2 id='rangs'>3. La valeur des rangs</h2><p>Chaque rang vaut <b>10 fois</b> le rang à sa droite — et 10 vaut douze :</p>");
        b.append("<table class='conv'><tr><th>rang</th><th>trilili</th><th>décimal</th><th>nom</th></tr>"
                + "<tr><td>unités</td><td>1</td><td>1</td><td>un</td></tr>"
                + "<tr><td>dizaines</td><td>10</td><td>12</td><td>une douzaine</td></tr>"
                + "<tr><td>centaines</td><td>100</td><td>144</td><td>une grosse</td></tr>"
                + "<tr><td>milliers</td><td>1000</td><td>1 728</td><td>une grande grosse</td></tr></table>");
        b.append("<p>Exemple : <b>2").append(T).append(P).append("</b> = 2 centaines + ").append(T).append(" dizaines + ").append(P).append(" unités.</p>");
        b.append(Methods.triToDec("2" + T + P));

        // 4
        b.append("<h2 id='add'>4. Table d'addition</h2><p class='hint'>Ligne + colonne. Ex. : 7 + 6 = ").append(tri(8 + 7)).append(".</p>");
        b.append(tableAddMul(false));
        b.append("<div class='tip'>Compléments à 10 (pour faire une douzaine) : 1+9 · 2+8 · 3+").append(P).append(" · 4+7 · ").append(T)
                .append("+6 · <b>5+5</b>. Le chiffre 5 est pile la moitié de 10 !</div>");
        b.append("<h2>Table de multiplication</h2>");
        b.append(tableAddMul(true));
        b.append("<div class='tip'>× 10 = on ajoute un 0 à droite.<br>Table de 9 : ").append(list(11))
                .append(" — les deux chiffres font toujours 9 ensemble (1 et 8 = un et dix, 2 et 7…).<br>Table de 5 (la moitié de 10) : ")
                .append(list(6)).append(" — elle finit une fois sur deux par 5, une fois sur deux par 0.<br>Table de 4 : ").append(list(4))
                .append(" — elle finit toujours par 4, 7 ou 0.</div>");

        // 5-8 : méthodes posées
        b.append("<h2 id='addition'>5. Méthode : l'addition posée</h2>");
        b.append("<p>De droite à gauche, colonne par colonne. <b>On retient 1 dès qu'on atteint 10</b> (une douzaine).</p>");
        b.append(Methods.addition(Trilili.parse("4" + T + "7"), Trilili.parse("3" + P + "8")));
        b.append("<h2 id='soustraction'>6. Méthode : la soustraction posée</h2>");
        b.append("<p>Si le chiffre du haut est trop petit, on emprunte une dizaine : il devient <b>1</b> suivi du chiffre (3 devient 13, c'est-à-dire trois + douze).</p>");
        b.append(Methods.subtraction(Trilili.parse("621"), Trilili.parse("2" + T + "8")));
        b.append("<h2 id='multiplication'>7. Méthode : la multiplication posée</h2>");
        b.append("<p>Avec la table de multiplication trilili, chiffre par chiffre, avec les retenues.</p>");
        b.append(Methods.multiplication(Trilili.parse("2" + P + "6"), Trilili.parse("34")));
        b.append("<h2 id='division'>8. Méthode : la division posée</h2>");
        b.append("<p>On cherche « combien de fois le diviseur rentre », avec la table du diviseur, chiffre par chiffre.</p>");
        b.append(Methods.division(Trilili.parse("9" + T + "3"), Trilili.parse("7")));

        // 9 : théorème
        b.append("<h2 id='theoreme'>9. Le théorème de trilili</h2>");
        b.append(Methods.theoremProof());
        b.append("<p>Exemple : ").append(T).append("1 se termine par 1. ").append(T).append("1 × ").append(T).append("1 = <b>")
                .append(tri((long) Trilili.parse(T + "1") * (long) Trilili.parse(T + "1"))).append("</b> → finit bien par 1. ");
        b.append("Et 36 × 36 = <b>").append(tri((long) Trilili.parse("36") * (long) Trilili.parse("36"))).append("</b>.</p>");
        b.append("<p class='dim'>Dans la calculatrice, chaque fois que tu calcules un carré, l'explication vérifie le théorème.</p>");

        // 10 : escalier
        b.append("<h2 id='escalier'>10. Le nouvel opérateur : l'escalier ").append(ST).append("</h2>");
        b.append("<p><b>a ").append(ST).append(" b</b> se lit « a escalier b » : c'est la somme de toutes les marches de a jusqu'à b. "
                + "Il a la même priorité que × et ÷.</p>");
        b.append("<ul><li>1 ").append(ST).append(" 4 = 1 + 2 + 3 + 4 = ").append(Trilili.show(Expr.stairs(1, 4))).append("</li>");
        b.append("<li>3 ").append(ST).append(" 3 = 3 (une seule marche)</li>");
        b.append("<li>").append(T).append(" ").append(ST).append(" 2 = 2 + 3 + 4 + ").append(T).append(" = ").append(Trilili.show(Expr.stairs(5, 2))).append(" (il se monte dans les deux sens)</li>");
        b.append("<li>1 ").append(ST).append(" 100 = ").append(Trilili.show(Expr.stairs(1, 144))).append(" (toutes les marches jusqu'à une grosse)</li></ul>");
        b.append(Methods.stairs(1, 7));
        b.append("<div class='tip'><b>Clin d'œil à Gauss</b> : en décimal, 1 + 2 + … + 100 = 5050. En trilili, 1 ").append(ST)
                .append(" 100 = <b>").append(Trilili.show(Expr.stairs(1, 144))).append("</b> aussi ! Ce n'est pas un hasard : 100 marches \u00D7 101 \u00F7 2 "
                + "s'écrit toujours « moitié, 0, moitié, 0 », et la moitié de 10 s'écrit 5 dans les deux systèmes.</div>");
        b.append("<div class='tip'><b>Secret de l'escalier</b> : (1 ").append(ST).append(" n) \u00D7 7 + 1 donne toujours un carré impair (7 vaut huit). "
                + "Ex. : (1 ").append(ST).append(" 4) \u00D7 7 + 1 = ").append(Trilili.show(Expr.stairs(1, 4) * 8 + 1)).append(" = ")
                .append(Trilili.show(9)).append("\u00B2, et d'après le théorème de trilili, un carré impair finit toujours par 1 ou "+Trilili.P+". Essaie avec d'autres n !</div>");

        // 11 : conversions
        b.append("<h2 id='conversion'>11. Passer du décimal au trilili (et retour)</h2>");
        b.append(Methods.decToTri(2026));
        b.append(Methods.triToDec(tri(2026)));
        b.append("<div class='tip'>Repères : 10 = douze, 20 = vingt-quatre, ").append(T).append("0 = soixante, 50 = soixante-douze, 100 = cent quarante-quatre, 99 = cent quarante-trois.</div>");

        // 12 : virgules
        b.append("<h2 id='virgule'>12. Les nombres à virgule</h2>");
        b.append("<p>Après la virgule, chaque chiffre vaut <b>10 fois moins</b> : 0.1 = un douzième, 0.01 = un cent-quarante-quatrième.</p>");
        b.append("<table class='conv'><tr><th>fraction</th><th>trilili</th></tr>");
        String[] fn = {"½", "⅓", "¼", "⅙", "⅔", "¾", "⅕", "⅛"};
        double[] fv = {1 / 2.0, 1 / 3.0, 1 / 4.0, 1 / 6.0, 2 / 3.0, 3 / 4.0, 1 / 5.0, 1 / 8.0};
        for (int i = 0; i < fn.length; i++) b.append("<tr><td>").append(fn[i]).append("</td><td>").append(Trilili.show(fv[i])).append("</td></tr>");
        b.append("</table><div class='tip'>Douze se partage en 2, 3, 4 et 6 : la moitié, le tiers, le quart et le sixième tombent juste. "
                + "Dès que le nombre du bas n'est pas fait que de 2 et de 3 multipliés (comme ⅕, ⅐ ou ⅑), l'écriture est infinie (« … »).</div>");

        // 13 : pour-cent
        b.append("<h2 id='pourcent'>13. Le pour-cent trilili</h2>");
        b.append("<p>« Pour cent » veut dire « sur 100 ». En trilili 100 vaut une grosse (144), donc <b>x % = x ÷ 100</b> :</p>"
                + "<ul><li>100 % = 1 (le tout)</li><li><b>50 % = 0.5 = la moitié</b> (car 50 est la moitié de 100)</li>"
                + "<li>30 % = 0.3 = le quart, 40 % = 0.4 = le tiers</li><li>10 % = 0.1 = un douzième</li>"
                + "<li>10 % d'un nombre = décaler la virgule d'un rang : 10 % de 3").append(T).append("0 = 3").append(T).append("</li></ul>");

        // 14 : astuces
        b.append("<h2 id='astuces'>14. Astuces logiques (on regarde le dernier chiffre !)</h2><ul>");
        b.append("<li><b>Pair</b> : le dernier chiffre est 0, 2, 4, 5, 7 ou 8.</li>");
        b.append("<li><b>Divisible par 3</b> : le dernier chiffre est 0, 3, 5 ou ").append(P).append(".</li>");
        b.append("<li><b>Divisible par 4</b> : le dernier chiffre est 0, 4 ou 7.</li>");
        b.append("<li><b>Divisible par 5</b> (six) : le dernier chiffre est 0 ou 5.</li>");
        b.append("<li><b>Divisible par 10</b> (douze) : le nombre finit par 0.</li>");
        b.append("<li><b>Divisible par 9</b> (onze) : la somme des chiffres est divisible par 9. Ex. : 2").append(P).append(" → 2 + ").append(P)
                .append(" = 9 \u2714 donc 2").append(P).append(" = 9 \u00D7 ").append(tri(Math.round(Trilili.parse("2" + P) / 11))).append(".</li>");
        b.append("<li><b>Divisible par 11</b> (treize) : somme alternée des chiffres (+ − + …) divisible par 11.</li>");
        b.append("<li><b>Carrés</b> : voir le théorème de trilili — un carré finit par 0, 1, 4 ou ").append(P).append(".</li>");
        b.append("<li><b>Priorités</b> : parenthèses, puis puissances et racines, puis × ÷ ").append(ST).append(", puis + −.</li>");
        b.append("</ul>");

        // 15 bis : calculatrice scientifique
        b.append("<h2 id='casio'>La calculatrice scientifique fx-12</h2>");
        b.append("<p>Elle marche comme une Casio, mais tout est en trilili :</p><ul>");
        b.append("<li><b>SHIFT</b> (doré) puis une touche : la fonction écrite en doré au-dessus (x!, nPr, d/dx, \u03A3, \u221B, x\u00B3, %, 10^, e^, Abs, Ran#, sin\u207B\u00B9…).</li>");
        b.append("<li><b>ALPHA</b> (rose) puis une touche : une variable A, B, C, D, X, Y ou M. <b>STO</b> puis une variable range le résultat dedans ; <b>RCL</b> la rappelle.</li>");
        b.append("<li><b>M+ / M\u2212</b> : ajoute ou enlève le résultat de la mémoire M. <b>Rép</b> : le dernier résultat.</li>");
        b.append("<li><b>\u25C0 \u25B6</b> déplacent le curseur pour corriger ; <b>\u25B2 \u25BC</b> rappellent les anciens calculs.</li>");
        b.append("<li><b>S\u21D4D</b> : passe le résultat en fraction. ⅓ s'affiche 0.4 ou 1/3.</li>");
        b.append("<li><b>log</b> est en base 10, donc en base douze : log(100) = 2, log(1000) = 3. C'est logique : log compte les zéros !</li>");
        b.append("<li><b>\u00D710\u02E3</b> (affiché E) : 2E3 = 2 \u00D7 10^3 = 2000. Les très grands nombres s'affichent ainsi, avec l'exposant en trilili.</li>");
        b.append("<li><b>Angles</b> (SHIFT puis MODE, c'est-à-dire SETUP) : en degrés, un tour = ").append(tri(360)).append(", un angle droit = ").append(tri(90))
                .append(", et sin(").append(tri(30)).append(") = 0.5.</li>");
        b.append("<li><b>MODE</b> : STAT (moyenne, écart-type, quartiles, régression), EQN (équations du 2e et du 3e degré, systèmes), "
                + "TABLE (tableau de valeurs et courbe), BASE-N (bases 2, 8, 10, 12, 16).</li>");
        b.append("<li><b>\u222B(f(X), a, b)</b> : aire sous la courbe ; <b>d/dx(f(X), a)</b> : pente ; <b>\u03A3(f(X), a, b)</b> : somme. La virgule s'obtient avec SHIFT ).</li>");
        b.append("</ul>");

        // 15 : pièges
        b.append("<h2 id='pieges'>15. Pièges à éviter</h2><ul>");
        b.append("<li>4 + 1 = ").append(T).append(" (pas 5) et 7 + 1 = ").append(P).append(" (pas 8).</li>");
        b.append("<li>5 + 5 = <b>10</b> : c'est vrai en trilili, car 5 vaut six !</li>");
        b.append("<li>8 + 8 = ").append(tri(20)).append(" et 9 + 9 = ").append(tri(22)).append(".</li>");
        b.append("<li>Après 4").append(T).append(" vient 45 ; après 7").append(P).append(" vient 78 ; après 49 vient ").append(T).append("0.</li>");
        b.append("<li>Quand on emprunte dans une soustraction, on ajoute <b>douze</b> (10 trilili).</li>");
        b.append("<li>").append(ST).append(" ne marche qu'avec des nombres entiers.</li>");
        b.append("</ul><p class='dim'>Dans la calculatrice, touche « Explication » pour voir n'importe quel calcul posé pas à pas.</p>");
        return page(b.toString());
    }
}
