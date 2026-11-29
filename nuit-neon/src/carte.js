// Carte du monde ouvert (Nuit Néon 3.0) : fond de carte dessiné une fois d'après le vrai terrain (relief ombré, courbes de niveau,
// prés, champs de blé, lacs, forêts, route, fermes, éoliennes), grande carte plein écran (zoom, déplacement, balise GPS,
// voyage rapide, activités) et radar circulaire qui tourne avec la voiture.

const TAU = Math.PI * 2;

// ---------- fond de carte ----------
// Échantillonné à basse définition (1 point tous les ~9 m) puis agrandi avec lissage ; les éléments nets (route, arbres, bâtiments) sont tracés par-dessus.
export function mapImage(world) {
  if (world._map) return world._map;
  const T = world.T, b = world.bounds, lim = Math.min(T.limit || 300, 900);
  let x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
  for (let i = 0; i < T.N; i++) { x0 = Math.min(x0, T.px[i]); x1 = Math.max(x1, T.px[i]); z0 = Math.min(z0, T.pz[i]); z1 = Math.max(z1, T.pz[i]); }
  x0 -= lim + 120; x1 += lim + 120; z0 -= lim + 120; z1 += lim + 120;
  const MAXPX = 1800, s = MAXPX / Math.max(x1 - x0, z1 - z0), W = Math.ceil((x1 - x0) * s), H = Math.ceil((z1 - z0) * s);
  const lo = 0.32, w = Math.ceil(W * lo), h = Math.ceil(H * lo), cell = 1 / (s * lo);   // grille d'échantillonnage
  const hAt = world.heightAt, field = world.fieldAt, lake = world.lakeDepth;
  const hs = new Float32Array((w + 1) * (h + 1));
  for (let j = 0; j <= h; j++) for (let i = 0; i <= w; i++) hs[j * (w + 1) + i] = hAt(x0 + i * cell, z0 + j * cell);
  const small = document.createElement('canvas'); small.width = w; small.height = h;
  const g0 = small.getContext('2d'), img = g0.createImageData(w, h), d = img.data;
  const hash = (x, y) => { const v = Math.sin(x * 127.1 + y * 311.7) * 43758.5453; return v - Math.floor(v); };
  for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) {
    const k = j * (w + 1) + i, hh = hs[k], dx = hs[k + 1] - hh, dz = hs[k + w + 1] - hh;
    const x = x0 + (i + 0.5) * cell, z = z0 + (j + 0.5) * cell;
    // relief ombré : lumière rasante venue du nord-ouest
    const shade = Math.max(0.72, Math.min(1.22, 1 + (-dx - dz) / cell * 0.75));
    let r, g, bl;
    const dep = lake(x, z);
    if (dep > 0.05) { const t = Math.min(1, dep / 3); r = 52 - 22 * t; g = 128 - 40 * t; bl = 168 - 20 * t; }
    else {
      const f = field(x, z), n = hash(Math.floor(x / 23), Math.floor(z / 23)), rg = world.regionAt ? world.regionAt(x, z) : null;
      // prés : vert tendre en bas, plus sec et clair sur les hauteurs ; champs : parcelles dorées ou vert pâle
      const up = Math.max(0, Math.min(1, (hh - 4) / 40));
      r = 92 + 26 * up + 10 * n; g = 132 + 14 * up + 8 * n; bl = 64 + 16 * up;
      if (f > 0.5) { const pal = n < 0.55 ? [204, 176, 96] : n < 0.8 ? [178, 168, 92] : [150, 160, 84]; r = pal[0]; g = pal[1]; bl = pal[2]; }
      if (rg) {   // couleurs des régions : sous-bois sombre, sable rouge, neige et roche, plage, béton
        const mixc = (c, k) => { r += (c[0] - r) * k; g += (c[1] - g) * k; bl += (c[2] - bl) * k; };
        mixc([46, 78, 40], rg.foret * 0.8); mixc([214, 140, 86], rg.desert); mixc([150, 158, 166], rg.ville * 0.9);
        mixc([200, 190, 140], rg.cote * 0.45); mixc(hh > 8 ? [236, 240, 246] : [120, 140, 100], rg.montagne * Math.min(1, 0.4 + hh / 30));
      }
      r *= shade; g *= shade; bl *= shade;
      // courbes de niveau tous les 8 m (plus marquées tous les 40 m)
      const c0 = Math.floor(hh / 12), c1 = Math.floor((hh + Math.abs(dx) + Math.abs(dz)) / 12);
      if (c1 !== c0) { r *= 0.9; g *= 0.9; bl *= 0.92; }
    }
    const o = (j * w + i) * 4; d[o] = r; d[o + 1] = g; d[o + 2] = bl; d[o + 3] = 255;
  }
  g0.putImageData(img, 0, 0);
  const cv = document.createElement('canvas'); cv.width = W; cv.height = H;
  const g = cv.getContext('2d'); g.imageSmoothingEnabled = true; g.imageSmoothingQuality = 'high'; g.drawImage(small, 0, 0, W, H);
  const P = (x, z) => [(x - x0) * s, (z - z0) * s];
  // hors de la vallée (au-delà de la limite où l'on peut rouler) : terrain voilé et désaturé, limite en pointillés
  { const mk = document.createElement('canvas'); mk.width = W; mk.height = H; const m = mk.getContext('2d');
    const path = (c) => { c.beginPath(); for (let i = 0; i <= T.N; i += 2) { const [px, pz] = P(T.px[i % T.N], T.pz[i % T.N]); i ? c.lineTo(px, pz) : c.moveTo(px, pz); } c.closePath(); };
    m.fillStyle = 'rgba(12,16,22,0.62)'; m.fillRect(0, 0, W, H); m.globalCompositeOperation = 'destination-out'; path(m); m.lineWidth = 2 * lim * s; m.lineJoin = 'round'; m.lineCap = 'round'; m.stroke();
    g.drawImage(mk, 0, 0);
    const lm = document.createElement('canvas'); lm.width = W; lm.height = H; const l = lm.getContext('2d');
    path(l); l.lineWidth = 2 * lim * s + 3; l.lineJoin = 'round'; l.strokeStyle = 'rgba(255,255,255,0.55)'; l.stroke(); l.globalCompositeOperation = 'destination-out'; path(l); l.lineWidth = 2 * lim * s - 3; l.stroke();
    g.save(); g.setLineDash([]); g.drawImage(lm, 0, 0); g.restore(); }
  // quadrillage kilométrique discret
  g.strokeStyle = 'rgba(255,255,255,0.07)'; g.lineWidth = 1;
  for (let x = Math.ceil(x0 / 1000) * 1000; x < x1; x += 1000) { const [px] = P(x, 0); g.beginPath(); g.moveTo(px, 0); g.lineTo(px, H); g.stroke(); }
  for (let z = Math.ceil(z0 / 1000) * 1000; z < z1; z += 1000) { const [, pz] = P(0, z); g.beginPath(); g.moveTo(0, pz); g.lineTo(W, pz); g.stroke(); }
  // rives des lacs
  for (const L of world.lakes || []) { const [px, pz] = P(L.x, L.z); g.beginPath(); g.arc(px, pz, L.r * 1.12 * s, 0, TAU); g.strokeStyle = 'rgba(220,235,240,0.35)'; g.lineWidth = 1.5; g.stroke(); }
  // forêts : chaque arbre est un petit houppier sombre (les bouquets d'arbres forment des bois)
  for (const o of world.solids || []) { if (o[2] > 2.6) continue; const [px, pz] = P(o[0], o[1]); g.beginPath(); g.arc(px, pz, Math.max(1.6, o[2] * s * 2.6), 0, TAU); g.fillStyle = 'rgba(30,62,30,0.55)'; g.fill(); }
  // route : liseré sombre, chaussée claire, ligne médiane
  const road = (lw, col, dash) => { g.beginPath(); for (let i = 0; i <= T.N; i++) { const [px, pz] = P(T.px[i % T.N], T.pz[i % T.N]); i ? g.lineTo(px, pz) : g.moveTo(px, pz); }
    g.lineWidth = lw; g.strokeStyle = col; g.lineJoin = 'round'; g.setLineDash(dash || []); g.stroke(); g.setLineDash([]); };
  road(7, 'rgba(25,22,30,0.85)'); road(4.4, '#efe9da'); road(1, 'rgba(160,150,130,0.9)', [6, 8]);
  // festival : esplanade sombre, anneau lumineux, allée
  for (const p of world.sites || []) if (p.t === 'festival') { const [px, pz] = P(p.x, p.z);
    g.beginPath(); g.arc(px, pz, 112 * s, 0, TAU); g.fillStyle = '#2b2c33'; g.fill(); g.lineWidth = Math.max(2, 2 * s); g.strokeStyle = '#19e6ff'; g.stroke();
    const [ax, az] = P(p.x - p.ux * 160, p.z - p.uz * 160), [bx, bz] = P(p.x - p.ux * 100, p.z - p.uz * 100); g.beginPath(); g.moveTo(ax, az); g.lineTo(bx, bz); g.lineWidth = 16 * s; g.strokeStyle = '#2b2c33'; g.stroke();
    const [sx, sz] = P(p.x + p.ux * 72, p.z + p.uz * 72); g.save(); g.translate(sx, sz); g.rotate(Math.atan2(p.uz, p.ux)); g.fillStyle = '#ff2bd0'; g.fillRect(-9 * s, -20 * s, 18 * s, 40 * s); g.restore(); }
  // maisons des villages, églises
  for (const p of world.pois || []) if (p.t === 'maison') { const [px, pz] = P(p.x, p.z); g.save(); g.translate(px, pz); g.rotate(-p.a); g.fillStyle = 'rgba(0,0,0,0.35)'; g.fillRect(-p.w * s / 2 + 1, -p.d * s / 2 + 1, p.w * s, p.d * s); g.fillStyle = '#c4664a'; g.fillRect(-p.w * s / 2, -p.d * s / 2, p.w * s, p.d * s); g.restore(); }
  for (const p of world.pois || []) if (p.t === 'immeuble') { const [px, pz] = P(p.x, p.z); g.save(); g.translate(px, pz); g.rotate(-p.a); g.fillStyle = 'rgba(0,0,0,0.4)'; g.fillRect(-p.w * s / 2 + 1.5, -p.d * s / 2 + 1.5, p.w * s, p.d * s); g.fillStyle = '#6a7080'; g.fillRect(-p.w * s / 2, -p.d * s / 2, p.w * s, p.d * s); g.restore(); }
  for (const p of world.pois || []) if (p.t === 'eglise') { const [px, pz] = P(p.x, p.z); g.fillStyle = '#5a6068'; g.fillRect(px - 3 * s, pz - 3 * s, 6 * s, 6 * s); }
  // bâtiments des fermes
  for (const p of world.pois || []) if (p.t === 'ferme') {
    const [px, pz] = P(p.x, p.z); g.save(); g.translate(px, pz); g.rotate(-p.a);
    g.fillStyle = '#e9ddc4'; g.fillRect(-11 * s / 2, -7.5 * s / 2, 11 * s, 7.5 * s); g.fillStyle = '#9c3a2a'; g.fillRect(18 * s - 5 * s, 6 * s - 8 * s, 10 * s, 16 * s); g.restore();
  }
  // copie réduite pour le radar (dessiné souvent : une image plus petite coûte bien moins cher)
  const sm = document.createElement('canvas'); sm.width = Math.ceil(W / 2); sm.height = Math.ceil(H / 2); sm.getContext('2d').drawImage(cv, 0, 0, sm.width, sm.height);
  world._map = { canvas: cv, small: sm, x0, z0, s, W, H, P };
  return world._map;
}

// ---------- pictogrammes ----------
const ICONS = {
  radar: { col: '#ff8a1f', glyph: (g, r) => { g.beginPath(); g.arc(0, r * 0.15, r * 0.48, Math.PI * 1.1, Math.PI * 1.9); g.lineWidth = r * 0.16; g.strokeStyle = '#fff'; g.stroke(); g.beginPath(); g.moveTo(0, r * 0.15); g.lineTo(r * 0.3, -r * 0.25); g.stroke(); } },
  derive: { col: '#c04bff', glyph: (g, r) => { g.beginPath(); g.moveTo(-r * 0.45, r * 0.35); g.bezierCurveTo(-r * 0.1, r * 0.35, -r * 0.4, -r * 0.35, r * 0.05, -r * 0.35); g.lineTo(r * 0.45, -r * 0.35); g.lineWidth = r * 0.17; g.strokeStyle = '#fff'; g.lineCap = 'round'; g.stroke(); } },
  ferme: { col: '#7a5a3a', glyph: (g, r) => { g.fillStyle = '#fff'; g.beginPath(); g.moveTo(-r * 0.42, 0); g.lineTo(0, -r * 0.42); g.lineTo(r * 0.42, 0); g.lineTo(r * 0.3, 0); g.lineTo(r * 0.3, r * 0.38); g.lineTo(-r * 0.3, r * 0.38); g.lineTo(-r * 0.3, 0); g.closePath(); g.fill(); } },
  course: { col: '#e8b400', glyph: (g, r) => { g.fillStyle = '#fff'; g.fillRect(-r * 0.32, -r * 0.5, r * 0.09, r * 0.98); for (let i = 0; i < 3; i++) for (let j = 0; j < 2; j++) if ((i + j) % 2 === 0) g.fillRect(-r * 0.23 + i * r * 0.18, -r * 0.5 + j * r * 0.18, r * 0.18, r * 0.18); g.strokeStyle = '#fff'; g.lineWidth = 1.5; g.strokeRect(-r * 0.23, -r * 0.5, r * 0.54, r * 0.36); } },
  festival: { col: '#ff2bd0', glyph: (g, r) => { star(g, 0, 0, r * 0.55, '#fff'); } },
  eglise: { col: '#5a6068', glyph: (g, r) => { g.fillStyle = '#fff'; g.fillRect(-r * 0.08, -r * 0.5, r * 0.16, r * 0.95); g.fillRect(-r * 0.32, -r * 0.25, r * 0.64, r * 0.15); } },
  roue: { col: '#19a0c0', glyph: (g, r) => { g.strokeStyle = '#fff'; g.lineWidth = r * 0.12; g.beginPath(); g.arc(0, -r * 0.05, r * 0.4, 0, TAU); g.stroke(); for (let k = 0; k < 4; k++) { const a = k * Math.PI / 4; g.beginPath(); g.moveTo(Math.cos(a) * r * 0.4, -r * 0.05 + Math.sin(a) * r * 0.4); g.lineTo(-Math.cos(a) * r * 0.4, -r * 0.05 - Math.sin(a) * r * 0.4); g.stroke(); } } },
  eolienne: { col: '#5b7a90', glyph: (g, r) => { g.strokeStyle = '#fff'; g.lineWidth = r * 0.12; g.lineCap = 'round'; for (let k = 0; k < 3; k++) { const a = k * TAU / 3 - Math.PI / 2; g.beginPath(); g.moveTo(0, -r * 0.05); g.lineTo(Math.cos(a) * r * 0.45, -r * 0.05 + Math.sin(a) * r * 0.45); g.stroke(); } g.beginPath(); g.moveTo(0, 0); g.lineTo(0, r * 0.45); g.stroke(); } },
};
function badge(g, x, y, r, kind, stars, sel) {
  const ic = ICONS[kind]; g.save(); g.translate(x, y);
  g.beginPath(); g.arc(0, 0, r + (sel ? 4 : 2), 0, TAU); g.fillStyle = sel ? '#fff' : 'rgba(0,0,0,0.55)'; g.fill();
  g.beginPath(); g.arc(0, 0, r, 0, TAU); g.fillStyle = ic.col; g.fill(); ic.glyph(g, r);
  if (stars !== undefined) for (let k = 0; k < 3; k++) { const sx = (k - 1) * r * 0.62, sy = r * 1.35; star(g, sx, sy, r * 0.3, k < stars ? '#ffd23f' : 'rgba(255,255,255,0.35)'); }
  g.restore();
}
function star(g, x, y, r, col) { g.beginPath(); for (let k = 0; k < 10; k++) { const a = -Math.PI / 2 + k * Math.PI / 5, rr = k % 2 ? r * 0.45 : r; g.lineTo(x + Math.cos(a) * rr, y + Math.sin(a) * rr); } g.closePath(); g.fillStyle = col; g.fill(); g.lineWidth = 1; g.strokeStyle = 'rgba(0,0,0,0.5)'; g.stroke(); }
function arrow(g, x, y, ang, r, col) { g.save(); g.translate(x, y); g.rotate(ang); g.beginPath(); g.moveTo(0, -r); g.lineTo(r * 0.72, r * 0.8); g.lineTo(0, r * 0.38); g.lineTo(-r * 0.72, r * 0.8); g.closePath();
  g.fillStyle = col; g.shadowColor = col; g.shadowBlur = 10; g.fill(); g.shadowBlur = 0; g.lineWidth = 2; g.strokeStyle = '#fff'; g.stroke(); g.restore(); }
function pin(g, x, y, r) { g.save(); g.translate(x, y); g.beginPath(); g.moveTo(0, 0); g.bezierCurveTo(-r, -r * 1.2, -r, -r * 2.4, 0, -r * 2.4); g.bezierCurveTo(r, -r * 2.4, r, -r * 1.2, 0, 0);
  g.fillStyle = '#19e6ff'; g.shadowColor = '#19e6ff'; g.shadowBlur = 14; g.fill(); g.shadowBlur = 0; g.lineWidth = 2; g.strokeStyle = '#fff'; g.stroke(); g.beginPath(); g.arc(0, -r * 1.55, r * 0.35, 0, TAU); g.fillStyle = '#fff'; g.fill(); g.restore(); }
// direction de la voiture sur la carte (nord en haut, z vers le bas) : avant = (-sin h, -cos h)
const headAng = (h) => -h;

// tracé d'un itinéraire (liste d'indices de route puis point final hors route éventuel)
function drawRoute(g, P, T, route, lw) {
  if (!route) return;
  g.beginPath(); route.idx.forEach((i, k) => { const [x, y] = P(T.px[i], T.pz[i]); k ? g.lineTo(x, y) : g.moveTo(x, y); });
  g.lineWidth = lw + 4; g.strokeStyle = 'rgba(0,30,60,0.6)'; g.lineJoin = 'round'; g.lineCap = 'round'; g.stroke();
  g.lineWidth = lw; g.strokeStyle = '#19e6ff'; g.stroke();
  if (route.end) { const j = route.idx[route.idx.length - 1], [a, b] = P(T.px[j], T.pz[j]), [c, d] = P(route.end[0], route.end[1]); g.beginPath(); g.moveTo(a, b); g.lineTo(c, d); g.setLineDash([lw * 1.5, lw * 1.5]); g.lineWidth = lw * 0.8; g.stroke(); g.setLineDash([]); }
}

// ---------- radar circulaire ----------
// size : côté du canvas ; range : rayon couvert en mètres ; la voiture reste au centre, l'avant toujours vers le haut
export function drawRadar(g, size, world, st) {
  const m = mapImage(world), p = st.player, R = size / 2, k = R / st.range;   // pixels du radar par mètre
  g.clearRect(0, 0, size, size);
  g.save(); g.beginPath(); g.arc(R, R, R - 2, 0, TAU); g.clip();
  g.fillStyle = '#20301c'; g.fillRect(0, 0, size, size);
  g.translate(R, R); g.rotate(-headAng(p.h)); g.scale(k / m.s, k / m.s); g.translate(-(p.x - m.x0) * m.s, -(p.z - m.z0) * m.s);
  g.drawImage(m.small, 0, 0, m.W, m.H);
  drawRoute(g, m.P, world.T, st.route, 7 * m.s / k);
  const inv = m.s / k;
  for (const a of st.acts) { const [x, y] = m.P(a.x, a.z); g.save(); g.translate(x, y); g.rotate(headAng(p.h)); g.scale(inv, inv); badge(g, 0, 0, 11, a.type); g.restore(); }
  for (const t of st.traffic) { const [x, y] = m.P(t.x, t.z); g.beginPath(); g.arc(x, y, 4 * inv, 0, TAU); g.fillStyle = '#ffd23f'; g.fill(); }
  if (st.wp) { const [x, y] = m.P(st.wp[0], st.wp[1]); g.save(); g.translate(x, y); g.rotate(headAng(p.h)); g.scale(inv, inv); pin(g, 0, 0, 9); g.restore(); }
  g.restore();
  // voile en bord de cadran, anneau, nord
  const vg = g.createRadialGradient(R, R, R * 0.55, R, R, R); vg.addColorStop(0, 'rgba(0,0,0,0)'); vg.addColorStop(1, 'rgba(0,0,0,0.55)');
  g.beginPath(); g.arc(R, R, R - 2, 0, TAU); g.fillStyle = vg; g.fill();
  g.lineWidth = 3; g.strokeStyle = 'rgba(255,255,255,0.75)'; g.stroke();
  const na = -headAng(p.h) - Math.PI / 2, nx = R + Math.cos(na) * (R - 13), ny = R + Math.sin(na) * (R - 13);
  g.beginPath(); g.arc(nx, ny, 10, 0, TAU); g.fillStyle = '#10121c'; g.fill(); g.fillStyle = '#fff'; g.font = '700 13px "Chakra Petch", sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText('N', nx, ny + 1);
  arrow(g, R, R, 0, 11, '#19e6ff');
}

// ---------- grande carte ----------
export class WorldMap {
  // el : conteneur ; hooks : { state() -> { world, player, traffic, acts, route, wp }, waypoint(x, z | null), travel(x, z), close() }
  constructor(el, hooks) {
    this.el = el; this.h = hooks; this.cv = el.querySelector('canvas'); this.g = this.cv.getContext('2d');
    this.info = el.querySelector('.cm-info'); this.zoom = 1; this.cx = 0; this.cz = 0; this.sel = null; this.ptrs = new Map(); this.drag = null;
    const cv = this.cv;
    cv.addEventListener('pointerdown', (e) => { cv.setPointerCapture(e.pointerId); this.ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); this.drag = { x: e.clientX, y: e.clientY, cx: this.cx, cz: this.cz, moved: false, pinch: this.ptrs.size > 1 ? this.pinchD() : 0, z0: this.zoom }; });
    cv.addEventListener('pointermove', (e) => { if (!this.ptrs.has(e.pointerId) || !this.drag) return; this.ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY });
      const d = this.drag, m = this.m;
      if (this.ptrs.size > 1) { const pd = this.pinchD(); if (d.pinch) this.setZoom(d.z0 * pd / d.pinch); d.moved = true; }
      else { const dx = e.clientX - d.x, dy = e.clientY - d.y; if (Math.hypot(dx, dy) > 6) d.moved = true; if (d.moved) { const k = this.k(); this.cx = d.cx - dx / k; this.cz = d.cz - dy / k; } }
      this.draw(); });
    const up = (e) => { if (!this.ptrs.has(e.pointerId)) return; this.ptrs.delete(e.pointerId); if (this.drag && !this.drag.moved && this.ptrs.size === 0) this.tap(e.clientX, e.clientY); if (this.ptrs.size === 0) this.drag = null; };
    cv.addEventListener('pointerup', up); cv.addEventListener('pointercancel', up);
    cv.addEventListener('wheel', (e) => { e.preventDefault(); const r = cv.getBoundingClientRect(), mx = e.clientX - r.left, my = e.clientY - r.top, before = this.toWorld(mx, my); this.setZoom(this.zoom * Math.exp(-e.deltaY * 0.0015)); const after = this.toWorld(mx, my); this.cx += before[0] - after[0]; this.cz += before[1] - after[1]; this.draw(); }, { passive: false });
    el.querySelector('.cm-close').onclick = () => this.h.close();
    el.querySelector('.cm-center').onclick = () => { const p = this.h.state().player; this.cx = p.x; this.cz = p.z; this.draw(); };
    el.querySelector('.cm-zin').onclick = () => { this.setZoom(this.zoom * 1.5); this.draw(); };
    el.querySelector('.cm-zout').onclick = () => { this.setZoom(this.zoom / 1.5); this.draw(); };
    this.info.addEventListener('click', (e) => { const b = e.target.closest('button'); if (!b || !this.sel) return;
      if (b.dataset.a === 'wp') { this.h.waypoint(this.sel.x, this.sel.z); this.select(null); }
      else if (b.dataset.a === 'clear') { this.h.waypoint(null); this.select(null); }
      else if (b.dataset.a === 'go') this.h.travel(this.sel.x, this.sel.z);
      else if (b.dataset.a === 'ev' && this.sel.act) this.h.event(this.sel.act); });
  }
  pinchD() { const p = [...this.ptrs.values()]; return p.length > 1 ? Math.hypot(p[0].x - p[1].x, p[0].y - p[1].y) : 0; }
  k() { return this.fit * this.zoom; }   // pixels écran par mètre
  setZoom(z) { this.zoom = Math.max(1, Math.min(14, z)); }
  toWorld(sx, sy) { const k = this.k(); return [this.cx + (sx - this.W / 2) / k, this.cz + (sy - this.H / 2) / k]; }
  toScreen(x, z) { const k = this.k(); return [this.W / 2 + (x - this.cx) * k, this.H / 2 + (z - this.cz) * k]; }
  open() {
    const st = this.h.state(); this.m = mapImage(st.world); this.el.hidden = false;
    this.resize(); this.cx = st.player.x; this.cz = st.player.z; this.zoom = 1.8; this.select(null); this.draw();
    if (!this.ro) { this.ro = new ResizeObserver(() => { if (!this.el.hidden) { this.resize(); this.draw(); } }); this.ro.observe(this.el); }
  }
  resize() { const r = this.cv.getBoundingClientRect(), pr = Math.min(2, devicePixelRatio || 1); this.W = r.width; this.H = r.height; this.pr = pr; this.cv.width = Math.round(r.width * pr); this.cv.height = Math.round(r.height * pr);
    const m = this.m; this.fit = Math.min(this.W / (m.W / m.s), this.H / (m.H / m.s)) * 0.98; }
  // manette / clavier : déplacement et zoom continus
  nudge(dx, dy, dz, dt) { const k = this.k(); this.cx += dx * 520 * dt / k; this.cz += dy * 520 * dt / k; if (dz) this.setZoom(this.zoom * Math.exp(dz * 1.6 * dt)); this.draw(); }
  tapCenter() { this.tap(this.cv.getBoundingClientRect().left + this.W / 2, this.cv.getBoundingClientRect().top + this.H / 2); }
  tap(cx, cy) {
    const r = this.cv.getBoundingClientRect(), sx = cx - r.left, sy = cy - r.top, st = this.h.state();
    let best = null, bd = 30;
    for (const a of st.acts) { const [x, y] = this.toScreen(a.x, a.z), d = Math.hypot(x - sx, y - sy); if (d < bd) { bd = d; best = { kind: a.type, x: a.x, z: a.z, act: a }; } }
    for (const p of st.world.pois) { if (p.t === 'maison' || p.t === 'immeuble') continue; const [x, y] = this.toScreen(p.x, p.z), d = Math.hypot(x - sx, y - sy) * (p.t === 'festival' ? 0.6 : 1); if (d < bd) { bd = d; best = { kind: p.t, x: p.x, z: p.z, nom: p.nom }; } }
    if (st.wp) { const [x, y] = this.toScreen(st.wp[0], st.wp[1]); if (Math.hypot(x - sx, y - sy) < bd) best = { kind: 'balise', x: st.wp[0], z: st.wp[1] }; }
    if (!best) { const [x, z] = this.toWorld(sx, sy); this.h.waypoint(x, z); best = { kind: 'balise', x, z }; }
    this.select(best); this.draw();
  }
  select(s) {
    this.sel = s; const st = this.h.state();
    if (!s) { this.info.innerHTML = '<p class="cm-hint">Touche la carte pour poser une balise GPS · touche une activité pour la voir</p>'; return; }
    const p = st.player, km = (Math.hypot(s.x - p.x, s.z - p.z) / 1000).toLocaleString('fr-FR', { maximumFractionDigits: 1, minimumFractionDigits: 1 }) + ' km';
    let title = '', sub = '';
    if (s.act) { title = s.act.nom; sub = s.act.desc + (s.act.best ? ' · Record : ' + s.act.fmt(s.act.best) : ' · Pas encore tentée'); }
    else if (s.kind === 'ferme') { title = 'Ferme'; sub = 'Corps de logis, grange et bottes de foin'; }
    else if (s.kind === 'eolienne') { title = 'Éolienne'; sub = 'Sur les hauteurs, 72 m'; }
    else if (s.kind === 'festival') { title = s.nom; sub = 'Grande scène, grande roue, voitures exposées et feux d\'artifice'; }
    else if (s.kind === 'village') { title = s.nom; sub = 'Village'; }
    else if (s.kind === 'eglise') { title = 'Église'; sub = 'Clocher de 33 m'; }
    else if (s.kind === 'roue') { title = 'Grande roue'; sub = 'Festival Néon, 46 m de diamètre'; }
    else { title = 'Balise GPS'; sub = 'L\'itinéraire s\'affiche sur le radar'; }
    const stars = s.act ? '<span class="cm-stars">' + [0, 1, 2].map(k => k < s.act.stars() ? '★' : '☆').join('') + '</span>' : '';
    this.info.innerHTML = `<div class="cm-sel"><b>${title}</b>${stars}<small>${sub} · à ${km}</small></div><div class="cm-act">` +
      (s.act && s.act.type === 'course' ? '<button data-a="ev" class="cm-go">Lancer l\'épreuve</button>' : '') + (s.kind === 'balise' ? '<button data-a="clear">Effacer la balise</button>' : '<button data-a="wp">Poser la balise</button>') + (s.act && s.act.type === 'course' ? '' : '<button data-a="go" class="cm-go">Voyage rapide</button>') + '</div>';
  }
  draw() {
    if (this.el.hidden) return;
    const g = this.g, m = this.m, st = this.h.state(), T = st.world.T, pr = this.pr, k = this.k();
    this.cx = Math.max(m.x0, Math.min(m.x0 + m.W / m.s, this.cx)); this.cz = Math.max(m.z0, Math.min(m.z0 + m.H / m.s, this.cz));   // on ne sort pas de la carte
    g.setTransform(pr, 0, 0, pr, 0, 0); g.fillStyle = '#0d1116'; g.fillRect(0, 0, this.W, this.H);
    g.save(); g.translate(this.W / 2, this.H / 2); g.scale(k / m.s, k / m.s); g.translate(-(this.cx - m.x0) * m.s, -(this.cz - m.z0) * m.s);
    g.imageSmoothingEnabled = true; g.drawImage(m.canvas, 0, 0);
    drawRoute(g, m.P, T, st.route, 5 * m.s / k);
    g.restore();
    // lieux, activités, trafic, balise, voiture (taille constante à l'écran)
    const zoomed = this.zoom > 2;
    // noms des villages et du festival
    g.textAlign = 'center'; g.textBaseline = 'middle';
    if (st.world.regions && this.zoom < 3.5) for (const r of st.world.regions) { const [x, y] = this.toScreen(r.x, r.z);
      g.font = 'italic 700 26px "Chakra Petch", sans-serif'; g.lineWidth = 6; g.strokeStyle = 'rgba(0,0,0,0.55)'; g.strokeText(r.nom.toUpperCase(), x, y); g.fillStyle = 'rgba(255,255,255,0.88)'; g.fillText(r.nom.toUpperCase(), x, y); }
    for (const p of st.world.pois) if (p.t === 'village' || p.t === 'festival') { const [x, y] = this.toScreen(p.x, p.z), fest = p.t === 'festival', ty = fest ? y - 38 : y - (zoomed ? 40 : 14);
      g.font = `italic 700 ${fest ? 18 : zoomed ? 17 : 13}px "Chakra Petch", sans-serif`; g.lineWidth = 4; g.strokeStyle = 'rgba(0,0,0,0.75)'; g.strokeText(p.nom.toUpperCase(), x, ty); g.fillStyle = fest ? '#ff7ae4' : '#fff'; g.fillText(p.nom.toUpperCase(), x, ty); }
    for (const p of st.world.pois) { if (p.t === 'maison' || p.t === 'immeuble' || p.t === 'ville' || p.t === 'village' || p.t === 'festival') continue; if (!zoomed && (p.t === 'eolienne' || p.t === 'eglise' || p.t === 'roue')) continue; const [x, y] = this.toScreen(p.x, p.z); badge(g, x, y, zoomed ? 10 : 7, p.t, undefined, this.sel && this.sel.x === p.x && this.sel.z === p.z); }
    for (const t of st.traffic) { const [x, y] = this.toScreen(t.x, t.z); g.beginPath(); g.arc(x, y, 3.5, 0, TAU); g.fillStyle = '#ffd23f'; g.fill(); }
    for (const a of st.acts) { const [x, y] = this.toScreen(a.x, a.z); badge(g, x, y, 15, a.type, a.stars(), this.sel && this.sel.act === a); }
    for (const p of st.world.pois) if (p.t === 'festival') { const [x, y] = this.toScreen(p.x, p.z); badge(g, x, y, 19, 'festival', undefined, this.sel && this.sel.x === p.x && this.sel.z === p.z); }
    if (st.wp) { const [x, y] = this.toScreen(st.wp[0], st.wp[1]); pin(g, x, y, 12); }
    { const p = st.player, [x, y] = this.toScreen(p.x, p.z); g.beginPath(); g.arc(x, y, 22, 0, TAU); g.fillStyle = 'rgba(25,230,255,0.16)'; g.fill(); arrow(g, x, y, headAng(p.h), 13, '#19e6ff'); }
    // réticule (manette, clavier)
    if (this.cross) { g.strokeStyle = 'rgba(255,255,255,0.85)'; g.lineWidth = 2; g.beginPath(); g.arc(this.W / 2, this.H / 2, 14, 0, TAU); g.moveTo(this.W / 2 - 22, this.H / 2); g.lineTo(this.W / 2 - 8, this.H / 2); g.moveTo(this.W / 2 + 8, this.H / 2); g.lineTo(this.W / 2 + 22, this.H / 2); g.moveTo(this.W / 2, this.H / 2 - 22); g.lineTo(this.W / 2, this.H / 2 - 8); g.moveTo(this.W / 2, this.H / 2 + 8); g.lineTo(this.W / 2, this.H / 2 + 22); g.stroke(); }
    // échelle
    const sm = [100, 250, 500, 1000, 2000].find(v => v * k > 70) || 2000, bw = sm * k, bx = 24, by = this.H - 26;
    g.fillStyle = 'rgba(0,0,0,0.55)'; g.fillRect(bx - 8, by - 22, bw + 16, 32); g.fillStyle = '#fff'; g.fillRect(bx, by, bw, 3); g.fillRect(bx, by - 6, 2, 9); g.fillRect(bx + bw - 2, by - 6, 2, 9);
    g.font = '700 12px "Chakra Petch", sans-serif'; g.textAlign = 'left'; g.textBaseline = 'alphabetic'; g.fillText(sm >= 1000 ? sm / 1000 + ' km' : sm + ' m', bx, by - 8);
  }
}
