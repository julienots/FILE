"""Convertir un export Web 2D d'AGR Engine en une seule page HTML hors ligne."""
import argparse
import base64
import json
from pathlib import Path
import re

def regrouper(dossier):
    def lire(nom):
        if not re.fullmatch(r"[a-zA-Z0-9._-]+",nom) or not (dossier/nom).is_file() or (dossier/nom).is_symlink():
            raise ValueError(f"Fichier absent ou nom non valide {nom!r}")
        return (dossier/nom).read_bytes()
    page=lire('index.html').decode()
    source=lire('game.js').decode().strip()
    prefixe='window.agrGame=JSON.parse('
    if not source.startswith(prefixe) or not source.endswith(');'):
        raise ValueError("Format AGR inattendu dans game.js")
    jeu=json.loads(json.loads(source[len(prefixe):-2]))
    types={'png':'image/png','jpg':'image/jpeg','jpeg':'image/jpeg','webp':'image/webp',
           'wav':'audio/wav','ogg':'audio/ogg','mp3':'audio/mpeg','ttf':'font/ttf','otf':'font/otf','woff2':'font/woff2'}
    for groupe in ('fonts','images','sounds'):
        for uri,nom in jeu.get(groupe,{}).items():
            mime=types[Path(nom).suffix.lower()[1:]]
            jeu[groupe][uri]='data:'+mime+';base64,'+base64.b64encode(lire(nom)).decode()
    for nom in ('fengari-web.js','game.js','ui.js','player.js'):
        balise='<script src="'+nom+'"></script>'
        if page.count(balise)!=1:
            raise ValueError(f"Référence manquante {nom}")
        if nom=='game.js':
            contenu=prefixe+json.dumps(json.dumps(jeu,separators=(',',':'),ensure_ascii=False))+');'
        else:
            contenu=lire(nom).decode()
        contenu=re.sub(r'</script',lambda m:'<\\/'+m[0][2:],contenu,flags=re.I)
        page=page.replace(balise,'<script>\n'+contenu+'\n</script>')
    for texte in sorted(dossier.glob('*LICENSE*.txt')):
        licence=lire(texte.name).decode().replace('-->', '-- >')
        page+='\n<!-- '+texte.name+'\n'+licence+'\n-->\n'
    return page

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dossier",type=Path,help="Dossier contenant index.html et game.js")
    parser.add_argument("sortie",type=Path,help="Nouveau fichier HTML")
    options=parser.parse_args()
    resultat=regrouper(options.dossier)
    with options.sortie.open('x',encoding="utf-8") as f:
        f.write(resultat)
