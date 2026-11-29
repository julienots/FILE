package com.superessence.trilili;

/** La fiche "Méthodes trilili" et le style commun des pages HTML de l'application. */
public final class Fiche {
    private Fiche() {}

    private static final String T = Trilili.T;

    public static final String CSS =
            "body{background:#0E0B1A;color:#F2EEFF;font-family:sans-serif;margin:0;padding:14px 14px 40px;line-height:1.5;font-size:15px}"
            + "h1{color:#E3B341;font-size:22px;margin:4px 0 4px;letter-spacing:.5px}"
            + "h2{color:#B9A6FF;font-size:18px;margin:26px 0 8px;border-bottom:1px solid #332A55;padding-bottom:4px}"
            + "h3{color:#E3B341;font-size:16px;margin:16px 0 6px}"
            + ".hint{color:#C9C1EA}.dim{color:#9C93C4;font-size:13px}.gold{color:#E3B341}"
            + ".card{background:#1A1530;border-radius:16px;padding:12px 14px;margin:8px 0}"
            + ".big{font-size:22px}"
            + "table{border-collapse:collapse;margin:8px 0}"
            + ".grid td,.grid th{border:1px solid #332A55;text-align:center;padding:3px 0;min-width:24px;font-size:14px}"
            + ".grid th{background:#262040;color:#B9A6FF}.grid td.t{color:#E3B341;font-weight:bold}.grid td.z{background:#231c3d}"
            + ".scroll{overflow-x:auto;-webkit-overflow-scrolling:touch}"
            + ".pose{font-family:monospace;font-size:24px;margin:10px 0 10px auto;background:#1A1530;border-radius:12px;padding:8px 12px}"
            + ".pose td{width:20px;text-align:center;padding:0 1px}"
            + ".pose tr.ret td{font-size:13px;color:#FF7A59;height:14px}"
            + ".pose tr.line td{border-top:2px solid #F2EEFF;height:2px;padding:0}"
            + ".pose tr.res td{color:#E3B341;font-weight:bold}"
            + ".pose td.pt{width:8px}"
            + ".ghost{color:#5b5285}"
            + ".conv td,.conv th{border:1px solid #332A55;padding:4px 8px}.conv th{background:#262040;color:#B9A6FF}"
            + ".table-div{background:#1A1530;border-radius:12px;padding:8px 12px;font-size:13px;color:#C9C1EA;margin:8px 0}"
            + "ol,ul{padding-left:22px}li{margin:4px 0}"
            + ".tip{background:#2b2210;border-left:4px solid #E3B341;padding:8px 12px;border-radius:8px;margin:10px 0}"
            + ".line-num{font-family:monospace;font-size:18px;letter-spacing:2px}"
            + "nav a{display:inline-block;background:#262040;color:#F2EEFF;text-decoration:none;border-radius:14px;padding:5px 10px;margin:3px;font-size:13px}"
            + "b{color:#fff}";

    public static String page(String body) {
        return "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
                + "<style>" + CSS + "</style></head><body>" + body + "</body></html>";
    }

    private static String tableAddMul(boolean mul) {
        StringBuilder sb = new StringBuilder("<div class='scroll'><table class='grid'><tr><th>").append(mul ? "×" : "+").append("</th>");
        for (int j = 0; j < 11; j++) sb.append("<th>").append(Trilili.digit(j)).append("</th>");
        sb.append("</tr>");
        for (int i = 0; i < 11; i++) {
            sb.append("<tr><th>").append(Trilili.digit(i)).append("</th>");
            for (int j = 0; j < 11; j++) {
                int v = mul ? i * j : i + j;
                String s = Trilili.toBase(v);
                boolean hasT = s.indexOf(Trilili.TRILILI) >= 0;
                sb.append("<td").append(hasT ? " class='t'" : (i == j ? " class='z'" : "")).append('>').append(s).append("</td>");
            }
            sb.append("</tr>");
        }
        return sb.append("</table></div>").toString();
    }

    private static String counting() {
        StringBuilder sb = new StringBuilder("<div class='scroll'><table class='grid'>");
        for (int r = 0; r < 11; r++) {
            sb.append("<tr>");
            for (int c = 0; c < 11; c++) {
                int v = r * 11 + c;
                String s = Trilili.toBase(v);
                sb.append("<td").append(s.indexOf(Trilili.TRILILI) >= 0 ? " class='t'" : "").append('>').append(s).append("</td>");
            }
            sb.append("</tr>");
        }
        return sb.append("<tr><td colspan='11'>… puis 100</td></tr></table></div>").toString();
    }

    public static String html() {
        StringBuilder b = new StringBuilder();
        b.append("<h1>Fiche méthodes trilili</h1><p class='dim'>Tout ce qu'il faut pour compter et calculer avec onze chiffres.</p>");
        b.append("<nav><a href='#chiffres'>Chiffres</a><a href='#compter'>Compter</a><a href='#rangs'>Rangs</a><a href='#add'>Tables</a>"
                + "<a href='#addition'>Addition</a><a href='#soustraction'>Soustraction</a><a href='#multiplication'>Multiplication</a>"
                + "<a href='#division'>Division</a><a href='#conversion'>Conversions</a><a href='#virgule'>Virgules</a>"
                + "<a href='#pourcent'>Pour-cent</a><a href='#astuces'>Astuces</a><a href='#pieges'>Pièges</a></nav>");

        // 1
        b.append("<h2 id='chiffres'>1. Le chiffre trilili</h2>");
        b.append("<p>Le <b class='gold'>trilili</b> s'écrit <b class='gold'>").append(T).append("</b>. C'est un vrai chiffre, placé <b>entre 4 et 5</b>. "
                + "Il y a donc <b>onze chiffres</b> :</p>");
        b.append("<p class='line-num'>0 1 2 3 4 <span class='gold'>").append(T).append("</span> 5 6 7 8 9</p>");
        b.append("<ul><li>4 + 1 = ").append(T).append("</li><li>").append(T).append(" + 1 = 5</li><li>9 est le plus grand chiffre : 9 + 1 = <b>10</b></li></ul>");
        b.append("<div class='tip'>Tous les chiffres après ").append(T).append(" « montent d'un cran » : le chiffre 5 compte une chose de plus que d'habitude, "
                + "et 9 vaut ce qu'on appelait dix. Quand on compte des objets : ●●●●● = ").append(T).append(", ●●●●●● = 5, ●●●●●●●●●● = 9, ●●●●●●●●●●● = 10.</div>");

        // 2
        b.append("<h2 id='compter'>2. Compter</h2><p>Comme avec les dizaines : quand on a utilisé tous les chiffres, on écrit 1 à gauche et on recommence à 0. "
                + "Le trilili revient dans chaque dizaine : 14, <b class='gold'>1").append(T).append("</b>, 15 … et dans la dizaine des ").append(T)
                .append(" : ").append(T).append("0, ").append(T).append("1 … ").append(T).append("9.</p>");
        b.append(counting());
        b.append("<p class='dim'>En doré : les nombres qui contiennent un ").append(T).append(". Chaque ligne est une dizaine trilili (onze nombres).</p>");

        // 3
        b.append("<h2 id='rangs'>3. La valeur des rangs</h2><p>Dans un nombre, chaque rang vaut <b>10 fois</b> le rang à sa droite — mais 10 vaut onze :</p>");
        b.append("<table class='conv'><tr><th>rang</th><th>en trilili</th><th>en décimal</th></tr>"
                + "<tr><td>unités</td><td>1</td><td>1</td></tr><tr><td>dizaines</td><td>10</td><td>11</td></tr>"
                + "<tr><td>centaines</td><td>100</td><td>121</td></tr><tr><td>milliers</td><td>1000</td><td>1 331</td></tr>"
                + "<tr><td>dizaines de milliers</td><td>10000</td><td>14 641</td></tr></table>");
        b.append("<p>Exemple : <b>2").append(T).append("3</b> = 2 centaines + ").append(T).append(" dizaines + 3 unités.</p>");
        b.append(Methods.triToDec("2" + T + "3"));

        // 4
        b.append("<h2 id='add'>4. Table d'addition</h2><p class='hint'>Lis la ligne puis la colonne. Ex. : 7 + 6 = ").append(Trilili.toBase(8 + 7)).append(".</p>");
        b.append(tableAddMul(false));
        b.append("<div class='tip'>Compléments à 10 (pour faire une dizaine) : 1+9 · 2+8 · 3+7 · 4+6 · ").append(T).append("+5. "
                + "Et ").append(T).append(" + ").append(T).append(" = 9 : le trilili est la moitié de 9 !</div>");
        b.append("<h2>Table de multiplication</h2>");
        b.append(tableAddMul(true));
        StringBuilder t9 = new StringBuilder(), tT = new StringBuilder();
        for (int k = 1; k <= 10; k++) {
            t9.append(k > 1 ? ", " : "").append(Trilili.toBase(10 * k));
            tT.append(k > 1 ? ", " : "").append(Trilili.toBase(5 * k));
        }
        b.append("<div class='tip'>Astuces : × 10 = on ajoute un 0 à droite.<br>"
                + "Table de 9 : ").append(t9).append(" — les chiffres de chaque résultat font toujours 9 ensemble "
                + "(1 et 8, 2 et 7, 4 et 5, ").append(T).append(" et ").append(T).append("…), comme la table de 9 habituelle.<br>"
                + "Table de ").append(T).append(" : ").append(tT).append(" — chaque résultat est le précédent + "+"\u0166"+" (deux '"+"\u0166"+"' font 9).</div>\n");

        // 5
        b.append("<h2 id='addition'>5. Méthode : l'addition posée</h2>");
        b.append("<p>On additionne colonne par colonne, de droite à gauche. <b>On retient 1 dès qu'on atteint 10</b> (onze), pas dix.</p>");
        b.append(Methods.addition(Trilili.parse("4" + T + "7"), Trilili.parse("368")));

        // 6
        b.append("<h2 id='soustraction'>6. Méthode : la soustraction posée</h2>");
        b.append("<p>Quand le chiffre du haut est trop petit, on emprunte une dizaine : il devient <b>1</b> suivi du chiffre (ex. 3 devient 13, c'est-à-dire trois + onze).</p>");
        b.append(Methods.subtraction(Trilili.parse("6" + "2" + "1"), Trilili.parse("2" + T + "8")));

        // 7
        b.append("<h2 id='multiplication'>7. Méthode : la multiplication posée</h2>");
        b.append("<p>On utilise la table de multiplication trilili, chiffre par chiffre, avec les retenues.</p>");
        b.append(Methods.multiplication(Trilili.parse("2" + T + "6"), Trilili.parse("34")));

        // 8
        b.append("<h2 id='division'>8. Méthode : la division posée</h2>");
        b.append("<p>On cherche « combien de fois le diviseur rentre » avec la table du diviseur, chiffre par chiffre.</p>");
        b.append(Methods.division(Trilili.parse("9" + T + "3"), Trilili.parse("7")));

        // 9
        b.append("<h2 id='conversion'>9. Passer du décimal au trilili (et retour)</h2>");
        b.append(Methods.decToTri(2026));
        b.append(Methods.triToDec(Trilili.toBase(2026)));
        b.append("<div class='tip'>Vérification rapide : 10 = onze, 20 = vingt-deux, 100 = cent vingt et un, ").append(T).append("0 = cinquante-cinq, 99 = cent vingt.</div>");

        // 10
        b.append("<h2 id='virgule'>10. Les nombres à virgule</h2>");
        b.append("<p>Après la virgule, chaque chiffre vaut <b>10 fois moins</b> que le précédent : 0.1 = un onzième, 0.01 = un cent-vingt-et-unième.</p>");
        b.append("<table class='conv'><tr><th>fraction</th><th>en trilili</th></tr>");
        String[][] fr = {{"½", "" + (1 / 2.0)}, {"⅓", "" + (1 / 3.0)}, {"¼", "" + (1 / 4.0)}, {"un onzième", "" + (1 / 11.0)}, {"¾", "" + (3 / 4.0)}};
        for (String[] f : fr) b.append("<tr><td>").append(f[0]).append("</td><td>").append(Trilili.show(Double.parseDouble(f[1]))).append("</td></tr>");
        b.append("</table><div class='tip'>Comme 10 (onze) ne se partage pas en deux, la moitié ne tombe jamais juste : "
                + "½ = 0.").append(T).append(T).append(T).append(T).append("… (le trilili se répète à l'infini). "
                + "Seules les fractions sur 10, 100, 1000… tombent juste.</div>");

        // 11
        b.append("<h2 id='pourcent'>11. Le pour-cent trilili</h2>");
        b.append("<p>« Pour cent » veut dire « sur 100 ». En trilili 100 vaut cent vingt et un, donc <b>x % = x ÷ 100</b> :</p>"
                + "<ul><li>100 % = 1 (le tout), 200 % = 2</li><li>10 % = 0.1 (un onzième)</li><li>1 % = 0.01</li>"
                + "<li>Calculer 10 % d'un nombre = décaler la virgule d'un rang vers la gauche : 10 % de 3").append(T).append("0 = 3").append(T).append("</li>"
                + "<li>La moitié, c'est ").append(T).append(T).append(".").append(T).append(T).append(T).append("… % : comme 100 ne se coupe pas en deux, "
                + "la moitié ne tombe pas juste.</li></ul>");

        // 12
        b.append("<h2 id='astuces'>12. Astuces logiques</h2><ul>");
        b.append("<li><b>× 10, × 100</b> : on ajoute un ou deux zéros. <b>÷ 10</b> : on décale la virgule d'un rang.</li>");
        b.append("<li><b>Divisible par 10</b> (onze) : le nombre finit par 0.</li>");
        b.append("<li><b>Divisible par 9</b> (dix) : la somme des chiffres est divisible par 9. Ex. : 1").append(T).append("4 → 1 + ").append(T)
                .append(" + 4 = ").append(Trilili.toBase(10)).append(" ✔ (1").append(T).append("4 = ").append(Trilili.toBase(10)).append(" × ")
                .append(Trilili.toBase(Math.round(Trilili.parse("1" + T + "4") / 10))).append(").</li>");
        b.append("<li><b>Divisible par ").append(T).append("</b> : la somme des chiffres est divisible par ").append(T).append(".</li>");
        b.append("<li><b>Pair ou impair ?</b> En trilili, on ne regarde pas le dernier chiffre ! Un nombre est pair si la <b>somme de ses chiffres</b> est paire. "
                + "Ex. : 12 = treize, impair (1 + 2 = 3). 13 = quatorze, pair (1 + 3 = 4).</li>");
        b.append("<li><b>Divisible par 11</b> (douze) : on fait la somme alternée des chiffres (+ − + …) en partant de la droite ; elle doit être divisible par 11.</li>");
        b.append("<li><b>Carrés</b> : 10² = 100, 11² = 121, ").append(T).append("² = ").append(Trilili.toBase(25)).append(", 9² = ").append(Trilili.toBase(100)).append(".</li>");
        b.append("<li><b>Priorités</b> : parenthèses, puis puissances et racines, puis × ÷, puis + −. C'est pareil qu'en décimal : seuls les chiffres changent.</li>");
        b.append("</ul>");

        // 13
        b.append("<h2 id='pieges'>13. Pièges à éviter</h2><ul>");
        b.append("<li>5 + 5 ne fait pas 10 ! 5 vaut six, donc 5 + 5 = ").append(Trilili.toBase(12)).append(".</li>");
        b.append("<li>9 + 1 = 10, mais 4 + 1 = ").append(T).append(" (et pas 5).</li>");
        b.append("<li>Après 4").append(T).append(" vient 45, pas 50. Après 49 vient ").append(T).append("0.</li>");
        b.append("<li>Dans une soustraction, quand on emprunte, on ajoute <b>onze</b> (10 trilili), pas dix.</li>");
        b.append("<li>La moitié de 10 n'est pas ").append(T).append(" : c'est ").append(T).append(".").append(T).append(T).append(T).append("…</li>");
        b.append("</ul><p class='dim'>Astuce : dans la calculatrice, touche « Explication » pour voir n'importe quel calcul posé pas à pas.</p>");
        return page(b.toString());
    }
}
