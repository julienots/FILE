'use strict';
// ====== Front de Fer — démarrage : décode les modèles 3D (GLB embarqués) puis lance le monde et le jeu ======
// Les modèles sont fournis par models/*.js sous forme de base64 (window.GLB) : ça marche aussi en file:// et dans l'APK hors connexion.
window.ASSETS = {};
(function () {
  const load = document.getElementById('load');
  const names = Object.keys(window.GLB || {});
  const loader = THREE.GLTFLoader ? new THREE.GLTFLoader() : null;
  let done = 0;
  const say = t => { if (load) load.textContent = t; };
  function b64(s) { const bin = atob(s), n = bin.length, u = new Uint8Array(n); for (let i = 0; i < n; i++) u[i] = bin.charCodeAt(i); return u.buffer; }
  function chain(list) {
    if (!list.length) return;
    const s = document.createElement('script'); s.src = list[0];
    s.onload = () => chain(list.slice(1));
    s.onerror = () => say('ERREUR DE CHARGEMENT : ' + list[0]);
    document.body.appendChild(s);
  }
  function finish() { say('CHARGEMENT DU TERRAIN…'); setTimeout(() => chain(['models.js', 'village.js', 'world.js', 'game.js']), 0); }
  if (!loader || !names.length) { finish(); return; }
  say('CHARGEMENT DES MODÈLES 3D… 0/' + names.length);
  names.forEach(name => {
    let buf;
    try { buf = b64(window.GLB[name]); } catch (e) { console.warn('GLB illisible', name, e); step(); return; }
    loader.parse(buf, '', g => { window.ASSETS[name] = g; delete window.GLB[name]; step(); },
      e => { console.warn('GLB non chargé', name, e); step(); });
  });
  function step() { done++; say('CHARGEMENT DES MODÈLES 3D… ' + done + '/' + names.length); if (done === names.length) finish(); }
})();
