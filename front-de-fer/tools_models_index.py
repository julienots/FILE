# Met à jour la liste des modèles embarqués dans index.html (balises entre <!--MODELS--> et <!--/MODELS-->)
import os,re
os.chdir(os.path.dirname(os.path.abspath(__file__)))
tags='\n'.join(f'<script src="models/{f}"></script>' for f in sorted(os.listdir('models')) if f.endswith('.js') and not f.startswith('p_grass'))
h=open('index.html',encoding='utf-8').read()
h=re.sub(r'<!--MODELS-->.*?(<!--/MODELS-->|(?=\n<script src="boot.js">))','<!--MODELS-->\n'+tags+'\n<!--/MODELS-->',h,flags=re.S)
open('index.html','w',encoding='utf-8').write(h)
print(tags)
