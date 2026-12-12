'use strict';
// ====== Front de Fer — village normand : rues pavées, place, église, maisons de pierre et d'enduit, ruines, murets, haies ======
// Appelé par world.js (buildVillage) après le terrain et avant le reste du décor : les maisons réservent leur place,
// le décor aléatoire (poteaux, fûts, arbres…) les évite ensuite tout seul.
const VB = [];            // emprises (rues, maisons) où l'herbe et le décor ne doivent pas pousser : {x,z,hx,hz,c,s}
const HOUSES = [];        // boîtes englobantes alignées des maisons, pour éviter les chevauchements
function vRect(x, z, hx, hz, ry, road) { VB.push({ x, z, hx, hz, c: Math.cos(ry || 0), s: Math.sin(ry || 0), road: !!road }); }
function vBlock(x, z, pad, roadsOnly) {
  pad = pad || 0;
  for (const r of VB) { if (roadsOnly && !r.road) continue; const dx = x - r.x, dz = z - r.z, lx = dx * r.c - dz * r.s, lz = dx * r.s + dz * r.c; if (Math.abs(lx) < r.hx + pad && Math.abs(lz) < r.hz + pad) return true; }
  return false;
}
// zone bâtie : relief adouci (utilisé par baseH dans world.js)
function villageFlat(x, z) { return lerp(.16, 1, sst(30, 56, Math.max(Math.abs(x) * .92, Math.abs(z) * 1.05))); }

function buildVillage() {
  // ---------- textures ----------
  T.tile = tex(512, (u, v, x, y) => {           // tuiles plates rouges, rangées décalées, vieillies
    const row = Math.floor(v * 16), off = (row % 2) * .5, col = wm(Math.floor(u * 10 + off), 10), id = hsh(col, row);
    const fx = (u * 10 + off) % 1, fy = (v * 16) % 1;
    let l = .78 + id * .28 + (fbm(u * 24, v * 24, 3, 24) - .5) * .35;
    if (fy > .86) l *= .45; else if (fy > .7) l *= .82; if (fx < .04) l *= .55;
    const moss = sst(.58, .8, fbm(u * 4 + 3, v * 4, 4, 4)) * .55, soot = sst(.6, .85, fbm(u * 3, v * 3 + 7, 3, 3)) * .4;
    return [lerp(lerp(158, 96, soot) * l, 92 * l, moss), lerp(lerp(74, 52, soot) * l, 92 * l, moss), lerp(lerp(52, 40, soot) * l, 52 * l, moss)];
  });
  T.slate = tex(256, (u, v) => {
    const row = Math.floor(v * 12), off = (row % 2) * .5, fx = (u * 7 + off) % 1, fy = (v * 12) % 1, id = hsh(wm(Math.floor(u * 7 + off), 7), row);
    let l = .62 + id * .25 + fbm(u * 20, v * 20, 2, 20) * .2; if (fy > .85 || fx < .05) l *= .55; return [70 * l, 76 * l, 86 * l];
  });
  T.plaster = tex(512, (u, v, x, y) => {        // enduit à la chaux, taches, fissures, pierres apparentes
    const n = fbm(u * 6, v * 6, 5, 6), s = fbm(u * 3 + 5, v * 3, 4, 3), cr = fbm(u * 40, v * 40, 2, 40);
    let l = .86 + (n - .5) * .25; const bare = sst(.62, .72, s);
    const row = Math.floor(v * 14), bx = (u * 7 + (row % 2) * .5) % 1, by = (v * 14) % 1, st = .7 + hsh(wm(Math.floor(u * 7 + (row % 2) * .5), 7), row) * .25;
    let r = 222 * l, g = 210 * l, b = 186 * l;
    const grime = sst(.55, .8, fbm(u * 2 + 11, v * 2, 4, 2)) * .3;
    if (bare > 0) { const sl = (bx < .05 || by < .08) ? .5 : st; r = lerp(r, 150 * sl, bare); g = lerp(g, 138 * sl, bare); b = lerp(b, 116 * sl, bare); }
    if (cr > .78) { r *= .7; g *= .7; b *= .7; }
    return [r * (1 - grime), g * (1 - grime), b * (1 - grime * 1.1)];
  });
  T.cobble = tex(512, (u, v, x, y) => {         // pavés arrondis, joints de terre
    const S = 9, cx = u * S, cy = v * 13, row = Math.floor(cy), ox = (row % 2) * .5, cell = wm(Math.floor(cx + ox), S);
    const fx = (cx + ox) % 1 - .5, fy = cy % 1 - .5, id = hsh(cell, row), d = Math.max(Math.abs(fx) * 1.1, Math.abs(fy) * 1.25);
    let l = .55 + id * .3 + (fbm(u * 50, v * 50, 2, 50) - .5) * .25;
    if (d > .4) l = .3 + fbm(u * 60, v * 60, 2, 60) * .15; else l *= 1 - d * .5;
    const mud = sst(.5, .8, fbm(u * 3, v * 3, 4, 3)) * .5;
    return [lerp(132, 92, mud) * l, lerp(126, 80, mud) * l, lerp(116, 60, mud) * l];
  });
  T.dirt = tex(256, (u, v, x, y) => { const n = fbm(u * 6, v * 6, 5, 6), r = Math.sin(u * 6.2832 * 14 + fbm(u * 3, v * 3, 2, 3) * 8) * .05; const l = .62 + n * .35 + r; return [128 * l, 104 * l, 78 * l]; });
  T.timber = tex(256, (u, v) => { const g = fbm(u * 2, v * 30, 4, 2, 30), l = .45 + g * .4; return [74 * l, 56 * l, 42 * l]; });
  T.hedge = tex(256, (u, v, x, y) => { const n = fbm(u * 10, v * 10, 4, 10), k = hsh(x, y); let l = .35 + n * .7; if (k > .9) l *= 1.3; if (k < .08) l *= .5; return [52 * l, 78 * l, 36 * l]; });

  const wins = [], unitPrism = (() => { const sh = new THREE.Shape(); sh.moveTo(-.5, 0); sh.lineTo(.5, 0); sh.lineTo(0, 1); sh.lineTo(-.5, 0);
    const g = new THREE.ExtrudeGeometry(sh, { depth: 1, bevelEnabled: false }); g.translate(0, 0, -.5); g.rotateY(Math.PI / 2); return g; })();
  const SHUT = ['shutB', 'shutG', 'shutR', 'shutW'];
  const overlaps = (x, z, hx, hz) => HOUSES.some(h => Math.abs(h.x - x) < h.hx + hx + .25 && Math.abs(h.z - z) < h.hz + hz + .25)
    || [[0, 0], [-1, -1], [1, -1], [-1, 1], [1, 1], [0, 1], [0, -1], [1, 0], [-1, 0]].some(([a, b]) => vBlock(x + a * hx * .95, z + b * hz * .95, 0, true));

  // ---------- une maison : murs, soubassement, chaînages, fenêtres à volets, porte, toit à deux pans, cheminée ----------
  function house(x, z, ry, w, d, floors, o) {
    o = o || {};
    const cs = Math.cos(ry), sn = Math.sin(ry), L = (lx, ly, lz) => [x + lx * cs + lz * sn, ly, z - lx * sn + lz * cs];
    const ax = Math.abs(cs) > .5 ? w / 2 : d / 2, az = Math.abs(cs) > .5 ? d / 2 : w / 2;
    if (overlaps(x, z, ax, az)) return false;
    HOUSES.push({ x, z, hx: ax, hz: az });
    let y0 = 1e9; for (const [cx, cz] of [[-1, -1], [1, -1], [-1, 1], [1, 1]]) { const p = L(cx * w / 2, 0, cz * d / 2); y0 = Math.min(y0, H(p[0], p[2])); }
    y0 -= .05;
    const wall = o.wall || (rnd() < .55 ? 'plaster' : 'vstone'), hW = o.h || floors * 2.95 + .35, pitch = o.pitch || rr(.6, .72), rise = d / 2 * Math.tan(pitch);
    const B = (b, bw, bh, bd, lx, ly, lz, rx, ts) => { const p = L(lx, ly, lz); box(b, bw, bh, bd, p[0], y0 + ly, p[2], ry, rx || 0, 0, ts || 2.4); };
    B(wall, w, hW + 1, d, 0, hW / 2 - .5, 0, 0, wall === 'plaster' ? 3.2 : 2.4);
    B('vstone', w + .1, .75, d + .1, 0, -.1, 0);                                          // soubassement
    if (wall === 'plaster') for (const sx of [-1, 1]) for (const sz of [-1, 1]) B('vstone', .5, hW - .3, .5, sx * (w / 2 - .2), hW / 2 + .1, sz * (d / 2 - .2)); // chaînes d'angle
    B('vstone', w + .12, .16, d + .12, 0, hW - .05, 0);                                   // corniche
    // pignons (triangles sous le toit)
    { const p = L(0, 0, 0); put(wall, unitPrism, p[0], y0 + hW, p[2], ry, 0, 0, w - .02, rise - .05, d - .02); }
    // toit
    const sl = (d / 2 + .45) / Math.cos(pitch), roof = o.roof || 'roof';
    for (const s of [1, -1]) B(roof, w + .7, .18, sl, 0, hW + (rise - .45 * Math.tan(pitch)) / 2 + .1, s * (d / 2 + .45) / 2, s * pitch, 2);
    B('timber', w + .75, .22, .22, 0, hW + rise + .05, 0);                                // faîtage
    if (o.chimney !== false) B('vstone', .75, 1.7, .75, (rnd() < .5 ? -1 : 1) * (w / 2 - 1.1), hW + rise * .7, rr(-.3, .3) * d / 2);
    // façades avant et arrière
    const shut = SHUT[rnd() * SHUT.length | 0], n = Math.max(1, Math.floor(w / 2.5));
    for (const face of [1, -1]) {
      const fz = face * (d / 2 + .04);
      for (let f = 0; f < floors; f++) for (let i = 0; i < n; i++) {
        const lx = -w / 2 + (i + .5) * w / n, ly = 1.15 + f * 2.95;
        if (f === 0 && face === 1 && i === (n >> 1)) {                                      // porte d'entrée
          B('door', 1.1, 2.2, .1, lx, 1.05, fz); B('timber', 1.4, .18, .16, lx, 2.2, fz); B('vstone', 1.5, .12, .5, lx, .02, fz + face * .2); continue;
        }
        B('win', .9, 1.25, .08, lx, ly + .2, fz);
        B('vstone', 1.15, .12, .2, lx, ly - .48, fz + face * .05);                             // appui
        B('timber', 1.1, .12, .14, lx, ly + .88, fz);                                       // linteau
        if (!o.noShut) { const open = rnd() < .6; for (const s of [-1, 1]) B(shut, .48, 1.3, .06, lx + s * (open ? .74 : .24), ly + .2, fz + face * (open ? .04 : .07)); }
      }
    }
    if (rnd() < .5) for (const sx of [-1, 1]) { const p = L(sx * (w / 2 + .04), 0, 0); box('win', .08, .8, .7, p[0], y0 + 1.5 + (floors - 1) * 2.95, p[2], ry, 0, 0, 2); }
    solid(x, y0 + (hW + rise) / 2, z, w / 2, (hW + rise) / 2 + .2, d / 2, ry, { mat: 'stone' });
    reserve(x, z, Math.max(w, d) / 2 + .4); vRect(x, z, w / 2 + .3, d / 2 + .3, ry);
    return true;
  }
  // maison en ruine : murs éventrés où l'on peut entrer, poutres calcinées, gravats
  function ruinHouse(x, z, ry, w, d) {
    const ax = Math.abs(Math.cos(ry)) > .5 ? w / 2 : d / 2, az = Math.abs(Math.cos(ry)) > .5 ? d / 2 : w / 2;
    if (overlaps(x, z, ax, az)) return false;
    HOUSES.push({ x, z, hx: ax, hz: az });
    const cs = Math.cos(ry), sn = Math.sin(ry), L = (lx, lz) => [x + lx * cs + lz * sn, z - lx * sn + lz * cs];
    let y0 = 1e9; for (const [cx, cz] of [[-1, -1], [1, -1], [-1, 1], [1, 1]]) { const p = L(cx * w / 2, cz * d / 2); y0 = Math.min(y0, H(p[0], p[1])); }
    y0 -= .1; const wall = rnd() < .5 ? 'plaster' : 'vstone';
    const run = (ax, az, bx, bz, rot, door) => {
      const len = Math.hypot(bx - ax, bz - az), n = Math.max(2, Math.round(len / 1.3));
      for (let i = 0; i < n; i++) {
        const f = (i + .5) / n, lx = lerp(ax, bx, f), lz = lerp(az, bz, f), p = L(lx, lz), k = rnd();
        if (door && Math.abs(i - (n - 1) / 2) < .7) continue;                                // entrée garantie
        if (k < .2) continue;
        const h = k < .45 ? rr(.6, 1.4) : k < .8 ? rr(2.2, 3.6) : rr(4.2, 6.2);
        box(wall, len / n + .03, h, .45, p[0], y0 + h / 2, p[1], ry + rot, 0, 0, 2.6, { mat: 'stone' });
        box('vstone', len / n + .05, .2, .5, p[0], y0 + .1, p[1], ry + rot, 0, 0, 2.4);
        if (h > 3.5 && rnd() < .5) box('win', len / n * .5, 1, .5, p[0], y0 + 3.2, p[1], ry + rot, 0, 0, 2);
      }
    };
    run(-w / 2, d / 2, w / 2, d / 2, 0, true); run(-w / 2, -d / 2, w / 2, -d / 2, 0, rnd() < .5);
    run(-w / 2, -d / 2, -w / 2, d / 2, Math.PI / 2, rnd() < .4); run(w / 2, -d / 2, w / 2, d / 2, Math.PI / 2, rnd() < .4);
    for (let i = 0; i < 3; i++) { const a = L(rr(-w / 2, w / 2), rr(-d / 2, d / 2)), b = L(rr(-w / 2, w / 2), rr(-d / 2, d / 2)); cyl('char', .11, .13, new V3(a[0], y0 + .1, a[1]), new V3(b[0], y0 + rr(1.5, 3.5), b[1]), 6); }
    for (let i = 0; i < 18; i++) { const p = L(rr(-w / 2 - 1, w / 2 + 1), rr(-d / 2 - 1, d / 2 + 1)), s = rr(.2, .6); box(rnd() < .5 ? 'vstone' : wall, s * 1.6, s, s * 1.2, p[0], H(p[0], p[1]) + s * .25, p[1], rr(0, 3), rr(-.3, .3), rr(-.3, .3), 2.2); }
    for (let i = 0; i < 2; i++) { const p = L(rr(-w / 3, w / 3), rr(-d / 3, d / 3)), s = rr(1.2, 2); put('rubble', new THREE.DodecahedronGeometry(1, 0), p[0], y0 + .1, p[1], rr(0, 3), 0, 0, s, s * .35, s * .8); solid(p[0], y0 + s * .17, p[1], s * .7, s * .2, s * .6, 0, { col: false, mat: 'stone' }); }
    reserve(x, z, Math.max(w, d) / 2 + .4); vRect(x, z, w / 2 + .3, d / 2 + .3, ry);
    return true;
  }
  // ---------- rues pavées ----------
  function road(x0, z0, x1, z1, wd, mat) {
    const len = Math.hypot(x1 - x0, z1 - z0), ux = (x1 - x0) / len, uz = (z1 - z0) / len, nx = -uz, nz = ux, seg = Math.ceil(len / 1.5), cols = Math.max(2, Math.ceil(wd / 1.5));
    const g = new THREE.PlaneGeometry(1, 1, cols, seg), p = g.attributes.position, uv = g.attributes.uv;
    for (let i = 0; i < p.count; i++) {
      const a = p.getX(i) * wd, t = (p.getY(i) + .5) * len, wx = x0 + ux * t + nx * a, wz = z0 + uz * t + nz * a;
      p.setXYZ(i, wx, H(wx, wz) + .045 + Math.abs(a) * -.01, wz); uv.setXY(i, wx / 3.2, wz / 3.2);
    }
    g.computeVertexNormals(); (B[mat] = B[mat] || []).push(g.toNonIndexed());
    vRect((x0 + x1) / 2, (z0 + z1) / 2, wd / 2 + .4, len / 2, Math.atan2(ux, uz), true);
    for (let t = 0; t <= len; t += 3) reserve(x0 + ux * t, z0 + uz * t, wd / 2 + .3);
    if (mat === 'cobble') for (const s of [-1, 1]) {                                        // bordures de trottoir
      for (let t = 0; t < len; t += 3) { const tt = Math.min(len, t + 3), m = (t + tt) / 2, cx = x0 + ux * m + nx * s * (wd / 2 + .1), cz = z0 + uz * m + nz * s * (wd / 2 + .1);
        box('vstone', .22, .22, tt - t, cx, H(cx, cz) + .06, cz, Math.atan2(ux, uz), 0, 0, 2); }
    }
  }
  // ---------- frontage : une rangée de maisons le long d'une rue ----------
  // (x,z) départ, (dx,dz) direction de la rangée, côté = sens de la façade vers la rue
  function row(x, z, dx, dz, len, side, ruinP) {
    const ry = Math.atan2(-side * dz, side * dx);                                 // la façade (+z local) regarde la rue
    let t = 0;
    while (t < len - 4) {
      if (rnd() < .22) { t += rr(2.5, 4); continue; }                            // ruelle
      const w = Math.min(rr(6, 9.5), len - t), d = rr(6.2, 8), f = rnd() < .75 ? 2 : 1;
      const back = -side * (d / 2 + .3), cx = x + dx * (t + w / 2) + (-dz) * back, cz = z + dz * (t + w / 2) + dx * back;
      const ok = rnd() < ruinP ? ruinHouse(cx, cz, ry + rr(-.03, .03), w, d) : house(cx, cz, ry + rr(-.02, .02), w, d, f);
      t += ok ? w + (rnd() < .5 ? 0 : rr(.4, 1.2)) : 2;
    }
  }
  // ---------- église ----------
  function church(x, z) {
    house(x + 6.6, z, 0, 10.6, 9.5, 0, { h: 7.2, pitch: .8, roof: 'slate', wall: 'vstone', chimney: false, noShut: true });
    // grandes baies en arc sur les côtés
    for (let i = 0; i < 3; i++) for (const s of [-1, 1]) { const px = x + 3 + i * 3.4; box('win', 1, 3.2, .1, px, H(px, z) + 3.6, z + s * 4.82, 0, 0, 0, 2); box('vstone', 1.4, .3, .2, px, H(px, z) + 5.35, z + s * 4.85, 0, 0, 0, 2); }
    const ty = H(x - 1.8, z) - .2, th = 17;
    box('vstone', 4.8, th, 4.8, x - 1.8, ty + th / 2, z, 0, 0, 0, 2.4);                  // clocher
    box('vstone', 5.2, .4, 5.2, x - 1.8, ty + th - .1, z, 0, 0, 0, 2.4);
    for (let k = 0; k < 4; k++) { const a = k * Math.PI / 2, sx = Math.sin(a), sz = Math.cos(a); box('win', 1.3, 2.4, .1, x - 1.8 + sx * 2.45, ty + th - 2.6, z + sz * 2.45, a, 0, 0, 2); }
    box('door', 1.6, 3, .15, x - 1.8 - 2.45, ty + 1.5, z, Math.PI / 2, 0, 0, 2);
    put('slate', new THREE.ConeGeometry(3.6, 8.5, 4, 1).rotateY(Math.PI / 4).translate(0, 4.25, 0), x - 1.8, ty + th + .1, z);
    put('timber', new THREE.CylinderGeometry(.9, .9, .08, 20).rotateX(Math.PI / 2), x - 1.8 - 2.46, ty + th - 5.4, z, Math.PI / 2);
    solid(x - 1.8, ty + (th + 8) / 2, z, 2.4, (th + 8) / 2, 2.4, 0, { mat: 'stone' }); HOUSES.push({ x: x - 1.8, z, hx: 2.4, hz: 2.4 });
    reserve(x - 1.8, z, 3.5); vRect(x - 1.8, z, 2.7, 2.7, 0);
  }
  function wallRun(x0, z0, x1, z1, h) {
    const len = Math.hypot(x1 - x0, z1 - z0), ry = Math.atan2(-(z1 - z0), x1 - x0), n = Math.ceil(len / 3);
    for (let i = 0; i < n; i++) { const f = (i + .5) / n, x = lerp(x0, x1, f), z = lerp(z0, z1, f); if (vBlock(x, z, .3)) continue; if (rnd() < .12) continue;
      const hh = h * rr(.75, 1.05); box('vstone', len / n + .04, hh, .5, x, H(x, z) + hh / 2 - .15, z, ry, 0, 0, 2.2, { mat: 'stone' }); box('vstone', len / n + .1, .12, .6, x, H(x, z) + hh - .1, z, ry, 0, 0, 2.2); reserve(x, z, 1.4) }
  }
  function hedge(x0, z0, x1, z1) {
    const len = Math.hypot(x1 - x0, z1 - z0), ry = Math.atan2(-(z1 - z0), x1 - x0), n = Math.ceil(len / 2.2);
    for (let i = 0; i < n; i++) { const f = (i + .5) / n, x = lerp(x0, x1, f) + rr(-.2, .2), z = lerp(z0, z1, f) + rr(-.2, .2); if (!isFree(x, z)) continue;
      const h = rr(1.5, 2.3), s = rr(1, 1.3); put('hedge', new THREE.DodecahedronGeometry(1, 1), x, H(x, z) + h * .42, z, rr(0, 6), 0, 0, len / n * .75 * s, h * .55, .9 * s);
      solid(x, H(x, z) + h / 2, z, len / n / 2, h / 2, .7, ry, { mat: 'wood', los: true }); reserve(x, z, 1.3) }
  }

  // ---------- plan du village ----------
  const SW = 5;                               // largeur de la grand-rue
  road(0, -47, 0, 47, SW, 'cobble');          // grand-rue nord-sud, d'un camp à l'autre
  road(-47, 0, -9, 0, 4.4, 'cobble');         // rue de l'ouest jusqu'à la place
    for (const lx of [-27, 27]) road(lx, -40, lx, 40, 4, 'dirt');   // chemins latéraux
  road(27, 0, 47, 0, 3.4, 'dirt'); road(-25, 18, -12.6, 18, 2.6, 'dirt'); road(12.6, -18, 25, -18, 2.6, 'dirt');
  // place centrale pavée
  { const g = new THREE.PlaneGeometry(1, 1, 14, 14), p = g.attributes.position, uv = g.attributes.uv;
    for (let i = 0; i < p.count; i++) { const wx = p.getX(i) * 20, wz = -p.getY(i) * 20; p.setXYZ(i, wx, H(wx, wz) + .05, wz); uv.setXY(i, wx / 3.2, wz / 3.2); }
    g.computeVertexNormals(); (B.cobble = B.cobble || []).push(g.toNonIndexed()); vRect(0, 0, 10.4, 10.4, 0, true); reserve(0, 0, 9) }
  // puits et monument au centre de la place
  { const y = H(0, 0); cyl('vstone', 1.25, 1.35, new V3(0, y - .1, 0), new V3(0, y + .85, 0), 18); put('water', new THREE.CircleGeometry(1.05, 18).rotateX(-Math.PI / 2), 0, y + .7, 0);
    for (const s of [-1, 1]) cyl('timber', .07, .07, new V3(s * 1.05, y + .8, 0), new V3(s * 1.05, y + 2.4, 0), 6); box('roof', 2.8, .12, 1.4, 0, y + 2.55, .35, 0, -.5, 0, 2); box('roof', 2.8, .12, 1.4, 0, y + 2.55, -.35, 0, .5, 0, 2);
    solid(0, y + .5, 0, 1.25, .55, 1.25, 0, { mat: 'stone' }) }
  church(12, 0);
  // rangées de maisons : grand-rue, rue de l'ouest, chemins latéraux
  const RP = .32;
  for (const s of [1, -1]) {
    row(-SW / 2 - .9, s > 0 ? 10.5 : -36, 0, 1, 25.5, -1, RP);      // grand-rue, côté ouest
    row(SW / 2 + .9, s > 0 ? 10.5 : -36, 0, 1, 25.5, 1, RP);        // grand-rue, côté est
    row(-46, s * 3.1, 1, 0, 35, s > 0 ? -1 : 1, RP);                 // rue de l'ouest
    row(-27 - 2.9, s > 0 ? 4 : -38, 0, 1, 34, -1, RP + .1);          // chemins latéraux : côté extérieur
    row(-27 + 2.9, s > 0 ? 22 : -38, 0, 1, 16, 1, RP);
    row(27 - 2.9, s > 0 ? 6 : -38, 0, 1, 32, -1, RP);
    row(27 + 2.9, s > 0 ? 4 : -38, 0, 1, 34, 1, RP + .1);
  }
  // murets de jardins et haies du bocage autour du village
  for (const s of [1, -1]) {
    wallRun(13, s * 9, 13, s * 34, 1.15); wallRun(-13, s * 6, -13, s * 34, 1.15); wallRun(19, s * 9, 19, s * 36, 1.1); wallRun(-19, s * 22, -19, s * 36, 1.1);
    wallRun(-46, s * 12, -34, s * 12, 1.1); wallRun(34, s * 12, 46, s * 12, 1.1);
    hedge(36, s * 20, 48, s * 20); hedge(-48, s * 24, -36, s * 24); hedge(38, s * 6, 38, s * 36); hedge(-38, s * 30, -38, s * 40);
  }
  // barricades de sacs de sable en travers des rues, épaves de char
  bags(-2.4, 17, .6, 17.6, 4, undefined, true); bags(.4, -16.8, 2.4, -17.4, 4, undefined, true); bags(-27.5, 6, -25.6, 6.4, 3, undefined, true); bags(25.6, -7, 27.6, -6.6, 3, undefined, true);
  bags(-6.5, 5.5, -3.2, 6.6, 3, undefined, true); bags(3.2, -6.6, 6.5, -5.5, 3, undefined, true);
  tank(1.2, -27, .12, true); tank(-26.6, 26, 3.05, true);

  // ---------- matériaux du village ----------
  const plasterTints = { plaster: 0xf2e8d4 };
  build('plaster', SM({ map: T.plaster, color: C(plasterTints.plaster), roughness: .95 }));
  build('vstone', SM({ map: T.stone, bumpMap: T.stone, bumpScale: .04, color: C(0xd8d0c0), roughness: .92 }));
  build('roof', SM({ map: T.tile, bumpMap: T.tile, bumpScale: .03, roughness: .85 }));
  build('slate', SM({ map: T.slate, roughness: .6, metalness: .1, envMapIntensity: .6 }));
  build('timber', SM({ map: T.timber, roughness: .9 }));
  build('char', SM({ map: T.timber, color: C(0x3a3632), roughness: 1 }));
  build('win', SM({ color: C(0x141a1e), roughness: .12, metalness: .4, envMapIntensity: 1.2 }));
  build('door', SM({ map: T.wood, color: C(0x8a6a50), roughness: .8 }));
  build('shutB', SM({ map: T.wood, color: C(0x7c98ae), roughness: .85 }));
  build('shutG', SM({ map: T.wood, color: C(0x8aa080), roughness: .85 }));
  build('shutR', SM({ map: T.wood, color: C(0xb07a66), roughness: .85 }));
  build('shutW', SM({ map: T.wood, color: C(0xe0d8c8), roughness: .85 }));
  build('cobble', SM({ map: T.cobble, bumpMap: T.cobble, bumpScale: .05, roughness: .9 }));
  build('dirt', SM({ map: T.dirt, roughness: 1 }));
  build('rubble', SM({ map: T.stone, color: C(0xb8ae9e), roughness: 1, flatShading: true }));
  build('hedge', SM({ map: T.hedge, roughness: 1, flatShading: true }));
  build('water', SM({ color: C(0x1d2620), roughness: .05, metalness: .2, envMapIntensity: 1.2 }));
}
