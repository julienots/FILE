'use strict';
// ====== Front de Fer — modèles 3D (Tripo) : soldats animés, armes, décors ======
// Chaque fonction retombe sur l'ancien rendu procédural si un modèle manque : le jeu reste jouable sans eux.
const MDL = window.ASSETS || {};
const _mb = new THREE.Box3(), _ms = new THREE.Vector3();

// Prépare un modèle chargé : ombres, matériaux adaptés à l'éclairage du jeu, mesure de la boîte englobante.
function prepModel(g, opt) {
  opt = opt || {};
  g.updateMatrixWorld(true);
  g.traverse(o => {
    if (!o.isMesh) return;
    o.castShadow = opt.cast !== false; o.receiveShadow = !!opt.receive;
    const ms = Array.isArray(o.material) ? o.material : [o.material];
    ms.forEach(m => {
      if (!m) return;
      if ('envMapIntensity' in m) m.envMapIntensity = opt.env != null ? opt.env : .5;
      if (m.map) { m.map.anisotropy = 4; m.map.encoding = THREE.sRGBEncoding; }
      if (m.emissiveMap) m.emissiveMap.encoding = THREE.sRGBEncoding;
      if (opt.rough != null && 'roughness' in m) m.roughness = Math.max(m.roughness, opt.rough);
      m.side = THREE.FrontSide;
    });
  });
  _mb.setFromObject(g);
  return { min: _mb.min.clone(), max: _mb.max.clone(), size: _mb.getSize(new THREE.Vector3()) };
}

// ---------- soldiers ----------
const SKT = {};
function findClip(clips, keys) { for (const k of keys) { const c = clips.find(c => c.name.toLowerCase().includes(k)); if (c) return c; } return null; }
const UPPER = /spine|chest|neck|head|shoulder|clavicle|arm|hand|finger|thumb|index|middle|ring|pinky/i;
function upperOnly(clip, name) {
  const tr = clip.tracks.filter(t => UPPER.test(t.name.split('.')[0]));
  return new THREE.AnimationClip(name, clip.duration, tr);
}
function soldierTemplate(team) {
  if (SKT[team] !== undefined) return SKT[team];
  const a = MDL['soldier' + team];
  if (!a || !THREE.SkeletonUtils) return SKT[team] = null;
  const src = a.scene, bb = prepModel(src, { env: .35, rough: .7 });
  // animations : celles du modèle, sinon celles de l'autre camp (même squelette Tripo)
  let clips = a.animations && a.animations.length ? a.animations : ((MDL.soldierA && MDL.soldierA.animations) || []);
  const c = {
    idle: findClip(clips, ['idle', 'standing', 'wait']),
    walk: findClip(clips, ['walk']),
    run: findClip(clips, ['run']),
    shoot: findClip(clips, ['shoot', 'fire']),
    fall: findClip(clips, ['fall', 'death', 'die', 'defeat'])
  };
  if (c.shoot) c.aim = upperOnly(c.shoot, 'aim');
  let hand = null;
  src.traverse(o => { if (o.isBone && !hand && /hand/i.test(o.name) && /(^|[^a-z])r(ight)?([^a-z]|$)|right|_r\b|\.r\b|r_/i.test(o.name)) hand = o.name; });
  return SKT[team] = { src, h: bb.size.y, minY: bb.min.y, clips: c, hand };
}
// arme tenue par les soldats (modèle Tripo si présent)
function gunModel(team, wpn) {
  const key = 'w_' + (wpn === 'smg' ? (team === 'A' ? 'thompson' : 'mp40') : (team === 'A' ? 'garand' : 'kar98'));
  const a = MDL[key]; if (!a) return null;
  if (!a._prep) { a._prep = prepModel(a.scene, { env: .6 }); }
  const g = a.scene.clone(true), bb = a._prep, len = wpn === 'smg' ? .82 : 1.1;
  // les armes Tripo sont exportées canon vers -X ou +X : on aligne la plus grande dimension sur +Z
  const piv = new THREE.Group();
  const sx = bb.size.x, sz = bb.size.z, long = Math.max(sx, sz), k = len / long;
  g.scale.setScalar(k);
  if (sx > sz) g.rotation.y = -Math.PI / 2;
  const cx = (bb.min.x + bb.max.x) / 2, cy = (bb.min.y + bb.max.y) / 2, cz = (bb.min.z + bb.max.z) / 2;
  const off = new THREE.Vector3(-cx, -cy, -cz).multiplyScalar(k).applyEuler(g.rotation);
  g.position.copy(off); piv.add(g);
  return piv;
}
function makeSoldierSk(team, wpn) {
  const t = soldierTemplate(team); if (!t) return null;
  const root = new THREE.Group(), body = new THREE.Group(); root.rotation.order = 'YXZ'; root.add(body);
  const m = THREE.SkeletonUtils.clone(t.src), sc = 1.8 / t.h;
  m.scale.setScalar(sc); m.position.y = -t.minY * sc; body.add(m);
  m.traverse(o => { if (o.isMesh) { o.frustumCulled = false; o.castShadow = true; } });
  const mixer = new THREE.AnimationMixer(m), A = {};
  for (const k of ['idle', 'walk', 'run', 'aim', 'fall']) {
    const c = t.clips[k]; if (!c) continue;
    const ac = mixer.clipAction(c); ac.enabled = true; ac.setEffectiveWeight(0); ac.play();
    if (k === 'fall') { ac.setLoop(THREE.LoopOnce, 1); ac.clampWhenFinished = true; }
    A[k] = ac;
  }
  const s = { root, body, sk: true, mixer, A, w: { idle: 1, walk: 0, run: 0, aim: 0, fall: 0 }, t0: performance.now(), wasDead: false };
  // l'arme suit la main droite ; sans main trouvée, elle reste devant la poitrine
  let hand = t.hand ? m.getObjectByName(t.hand) : null;
  const gun = new THREE.Group(); s.gun = gun; s.mz = wpn === 'smg' ? .45 : .62; s.lh = 0;
  const gm = gunModel(team, wpn);
  if (gm) { gm.position.z += wpn === 'smg' ? .12 : .2; gun.add(gm); }
  else { const g = soldierGeo(team); const pm = new THREE.Mesh(wpn === 'smg' ? g.smg : g.rifle, solMat); pm.castShadow = true; gun.add(pm); }
  s.hand = hand; s.gunHold = new THREE.Group(); body.add(s.gunHold); s.gunHold.add(gun);
  scene.add(root);
  return s;
}
const _gq = new THREE.Quaternion(), _gp = new THREE.Vector3(), _gq2 = new THREE.Quaternion(), _ge = new THREE.Euler();
function poseSk(s, st) {
  const now = performance.now(), dt = Math.min(.1, (now - s.t0) / 1000); s.t0 = now;
  const dead = st.dead > 0;
  if (dead && !s.wasDead && s.A.fall) { s.A.fall.reset(); s.A.fall.play(); }
  s.wasDead = dead;
  const sp = st.speed;
  const tgt = dead ? { idle: 0, walk: 0, run: 0, aim: 0, fall: 1 } :
    { idle: clamp(1 - sp / 1.6, 0, 1), walk: clamp(sp / 1.6, 0, 1) * clamp((4.6 - sp) / 1.2, 0, 1), run: clamp((sp - 3.4) / 1.2, 0, 1), aim: st.aim * 3, fall: 0 };
  const k = Math.min(1, dt * (dead ? 14 : 9));
  for (const n in s.A) { s.w[n] += ((tgt[n] || 0) - s.w[n]) * k; s.A[n].setEffectiveWeight(s.w[n]); }
  if (!s.A.fall && dead) { s.body.rotation.x = st.fall * 1.5 * st.dead; }
  if (s.A.run) s.A.run.timeScale = clamp(sp / 4.7, .7, 1.25);
  if (s.A.walk) s.A.walk.timeScale = clamp(sp / 2.6, .6, 1.4);
  s.body.position.y = -st.cr * .35 * (dead ? 0 : 1);
  s.mixer.update(dt);
  // arme : tenue à la main droite, orientée vers la visée
  s.body.updateMatrixWorld(true);
  const gh = s.gunHold;
  if (s.hand && !dead) {
    s.hand.getWorldPosition(_gp); s.body.worldToLocal(_gp);
    gh.position.lerp(_gp, .6);
  } else if (!dead) gh.position.set(-.18, 1.25 - st.cr * .35, .25);
  const pitch = dead ? 0 : -st.pitch * st.aim;
  _ge.set(pitch + (1 - st.aim) * .35, (1 - st.aim) * .4, dead ? 1.4 : 0, 'YXZ');
  _gq.setFromEuler(_ge); gh.quaternion.slerp(_gq, .5);
  if (dead) { gh.position.lerp(_gp.set(-.4, .15, .3), .2); }
  s.gun.position.set(0, 0, st.kick * -.05);
}

// ---------- décors : modèles instanciés (une seule draw call par modèle) ----------
const PROPS = {};
// teintes pour fondre les modèles dans la lumière du champ de bataille
const PROP_TINT = { p_rocks: 0x8d877a, p_hay: 0xc9b98a, p_crate: 0xd8ccb8, p_cart: 0xd0c4b0 };
// Variantes d'un modèle : chaque maillage du fichier devient une variante (ex. le lot de rochers)
function propVariants(name) {
  const a = MDL[name]; if (!a) return null;
  if (a._var) return a._var;
  a.scene.updateMatrixWorld(true);
  const vars = [];
  a.scene.traverse(o => {
    if (!o.isMesh) return;
    const g = o.geometry.clone(); g.applyMatrix4(o.matrixWorld); g.computeBoundingBox();
    const bb = g.boundingBox, sz = bb.getSize(new THREE.Vector3()), c = bb.getCenter(new THREE.Vector3());
    // base au sol, centrée, taille unitaire sur sa plus grande dimension horizontale
    const k = 1 / Math.max(sz.x, sz.z, 1e-4);
    g.translate(-c.x, -bb.min.y, -c.z); g.scale(k, k, k); g.computeBoundingBox();
    const m = o.material.clone(); m.envMapIntensity = .45;
    if (PROP_TINT[name]) m.color.multiply(new THREE.Color(PROP_TINT[name]));
    if (m.map) { m.map.encoding = THREE.sRGBEncoding; m.map.anisotropy = 4; }
    vars.push({ g, m, h: sz.y * k });
  });
  return a._var = vars;
}
// prop(nom, x, y, z, rotation, taille) : taille = plus grande dimension horizontale en mètres. Renvoie la hauteur posée, ou 0 sans modèle.
function prop(name, x, y, z, ry, size, v) {
  const vs = propVariants(name); if (!vs || !vs.length) return 0;
  const vi = v == null ? 0 : v % vs.length;
  (PROPS[name + '#' + vi] = PROPS[name + '#' + vi] || []).push({ x, y, z, ry, s: size });
  return vs[vi].h * size;
}
function propCount(name) { const vs = propVariants(name); return vs ? vs.length : 0; }
function buildProps() {
  const M = new THREE.Matrix4(), Qp = new THREE.Quaternion(), Sp = new THREE.Vector3(), Pp = new THREE.Vector3(), Yp = new THREE.Vector3(0, 1, 0);
  for (const key in PROPS) {
    const [name, vi] = key.split('#'), v = propVariants(name)[+vi], list = PROPS[key];
    const im = new THREE.InstancedMesh(v.g, v.m, list.length);
    list.forEach((p, i) => { Qp.setFromAxisAngle(Yp, p.ry); Sp.set(p.s, p.s, p.s); Pp.set(p.x, p.y, p.z); M.compose(Pp, Qp, Sp); im.setMatrixAt(i, M); });
    im.castShadow = true; im.receiveShadow = true; im.instanceMatrix.needsUpdate = true;
    scene.add(im);
  }
}
