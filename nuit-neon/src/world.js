// Construction des circuits et des décors : ville néon de nuit, ou nature de jour (prairie, canyon, neige).
import * as THREE from 'three';
import { Reflector } from 'three/addons/objects/Reflector.js';
import { SH, SH_GLSL } from './rendu.js';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';

let seed = 1;
const rnd = () => { seed = (seed * 16807) % 2147483647; return (seed - 1) / 2147483646; };
const rr = (a, b) => a + (b - a) * rnd();
const pick = (arr) => arr[Math.floor(rnd() * arr.length)];
const hex = (c) => '#' + new THREE.Color(c).getHexString();
const v3 = (a) => `vec3(${a.map(x => x.toFixed(3)).join(',')})`;

export function canvasTex(w, h, draw, opts = {}) {
  const c = document.createElement('canvas'); c.width = w; c.height = h;
  draw(c.getContext('2d'), w, h);
  const t = new THREE.CanvasTexture(c);
  t.colorSpace = THREE.SRGBColorSpace;
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.anisotropy = 4;
  Object.assign(t, opts);
  return t;
}
function box(w, h, d, x, y, z, rotY = 0) {
  const g = new THREE.BoxGeometry(w, h, d);
  if (rotY) g.rotateY(rotY);
  g.translate(x, y, z);
  return g;
}
function colored(g, col) {
  const n = g.index ? g.toNonIndexed() : g; n.deleteAttribute('uv');
  const c = new THREE.Color(col), cnt = n.attributes.position.count, a = new Float32Array(cnt * 3);
  for (let i = 0; i < cnt; i++) { a[i * 3] = c.r; a[i * 3 + 1] = c.g; a[i * 3 + 2] = c.b; }
  n.setAttribute('color', new THREE.BufferAttribute(a, 3));
  return n;
}

const NOREG = new THREE.DataTexture(new Uint8Array(4), 1, 1); NOREG.needsUpdate = true;   // pas de régions : texture noire
// bruit et couleur du sol à grande échelle, partagés entre le terrain et les brins d'herbe pour qu'ils se fondent
const GROUND_GLSL = `uniform float blanc; uniform vec3 gc0; uniform vec3 gc1; uniform vec3 gc2; uniform vec3 gc3; uniform vec3 sunDir; uniform vec3 sunCol; uniform vec3 amb; uniform vec3 fogColor; uniform float fogDensity; uniform float time;
  float gh(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
  float gn(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f); return mix(mix(gh(i),gh(i+vec2(1,0)),f.x), mix(gh(i+vec2(0,1)),gh(i+vec2(1,1)),f.x), f.y); }
  float gf(vec2 p){ float a=.5, s=0.; for(int i=0;i<3;i++){ s+=a*gn(p); p=p*2.03+17.; a*=.5; } return s; }
  vec3 groundBase(vec2 p, out float field){
    float m = gf(p*0.021+7.0); field = smoothstep(0.50, 0.56, gf(p*0.0032+3.0));
    vec3 c = mix(gc0, gc1, smoothstep(0.25, 0.75, m));
    c = mix(c, gc2, field*0.85);
    // grandes nappes de prairie : herbe sèche et blonde sur les zones exposées, vert profond et frais dans les creux humides
    float dry = smoothstep(0.44, 0.60, gf(p*0.0105 + 31.0)) * (1.0 - field);
    float lush = smoothstep(0.38, 0.26, gf(p*0.0072 + 57.0)) * (1.0 - field);
    float olive = smoothstep(0.42, 0.56, gf(p*0.021 + 77.0)) * (1.0 - field);
    c = mix(c, c*vec3(1.32, 1.16, 0.66) + vec3(0.04, 0.032, 0.0), dry*0.72);
    c = mix(c, c*vec3(0.68, 0.86, 0.70), lush*0.5);
    c = mix(c, c*vec3(1.12, 1.02, 0.72), olive*0.45);                                     // touches vert olive
    c = mix(vec3(dot(c, vec3(0.3, 0.59, 0.11))), c, 0.84);                                // vert naturel, pas de gazon fluo
    return mix(c, gc3, smoothstep(0.66, 0.80, gf(p*0.035+19.0))*0.7); }
`;
// le même bruit côté JS : dit si un point du sol est dans un champ de blé (0..1), pour la paille soulevée par les roues
const fr = (v) => v - Math.floor(v);
function jgh(x, y) { x = fr(x * 123.34); y = fr(y * 456.21); const d = x * (x + 45.32) + y * (y + 45.32); return fr((x + d) * (y + d)); }
function jgn(x, y) { const ix = Math.floor(x), iy = Math.floor(y); let fx = x - ix, fy = y - iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
  const a = jgh(ix, iy), b = jgh(ix + 1, iy), c = jgh(ix, iy + 1), d = jgh(ix + 1, iy + 1); return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy; }
function fieldAt(x, z) { let px = x * 0.0032 + 3, pz = z * 0.0032 + 3, a = 0.5, s = 0; for (let i = 0; i < 3; i++) { s += a * jgn(px, pz); px = px * 2.03 + 17; pz = pz * 2.03 + 17; a *= 0.5; } return Math.min(1, Math.max(0, (s - 0.5) / 0.06)); }
// ajoute à un matériau standard une variation de teinte en 3D (roche, bois) sans texture
function noisy(mat, scale, amt) {
  mat.onBeforeCompile = (sh) => {
    sh.vertexShader = sh.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vOP;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvOP = position;');
    sh.fragmentShader = sh.fragmentShader.replace('#include <common>', `#include <common>
      varying vec3 vOP;
      float nzh(vec3 p){ return fract(sin(dot(p, vec3(12.9898,78.233,37.719)))*43758.5453); }
      float nz(vec3 p){ vec3 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
        return mix(mix(mix(nzh(i),nzh(i+vec3(1,0,0)),f.x), mix(nzh(i+vec3(0,1,0)),nzh(i+vec3(1,1,0)),f.x), f.y), mix(mix(nzh(i+vec3(0,0,1)),nzh(i+vec3(1,0,1)),f.x), mix(nzh(i+vec3(0,1,1)),nzh(i+vec3(1,1,1)),f.x), f.y), f.z); }`)
      .replace('#include <color_fragment>', `#include <color_fragment>\ndiffuseColor.rgb *= ${(1 - amt).toFixed(2)} + ${(amt * 2).toFixed(2)} * (0.6*nz(vOP*${scale.toFixed(1)}) + 0.4*nz(vOP*${(scale * 4.3).toFixed(1)}));`);
  };
  return mat;
}

// ---------- échantillonnage du tracé ----------
export function makeTrack(def) {
  const sc = def.echelle || 1.6; // les tracés sont dessinés petits puis agrandis
  const curve = new THREE.CatmullRomCurve3(def.pts.map(p => new THREE.Vector3(p[0] * sc, 0, p[1] * sc)), true, 'centripetal');
  const L = curve.getLength(), N = Math.round(L / 2), ds = L / N;
  const P = curve.getSpacedPoints(N);
  const px = new Float32Array(N), pz = new Float32Array(N), tx = new Float32Array(N), tz = new Float32Array(N), k = new Float32Array(N);
  for (let i = 0; i < N; i++) { px[i] = P[i].x; pz[i] = P[i].z; }
  for (let i = 0; i < N; i++) {
    const a = (i + N - 1) % N, b = (i + 1) % N;
    const dx = px[b] - px[a], dz = pz[b] - pz[a], l = Math.hypot(dx, dz);
    tx[i] = dx / l; tz[i] = dz / l;
  }
  const raw = new Float32Array(N);
  for (let i = 0; i < N; i++) {
    const a = (i + N - 1) % N, b = (i + 1) % N;
    raw[i] = ((tx[b] - tx[a]) * (-tz[i]) + (tz[b] - tz[a]) * tx[i]) / (2 * ds); // > 0 : virage à droite
  }
  for (let i = 0; i < N; i++) { let s = 0; for (let j = -3; j <= 3; j++) s += raw[(i + j + N) % N]; k[i] = s / 7; }
  const half = def.half || 21;           // demi-largeur de la route (42 m : pistes larges, on peut doubler partout)
  const T = { def, N, L, ds, px, pz, tx, tz, k, half, limit: def.limit || half - 1.3, libre: !!def.libre };
  T.nearest = (x, z, hint, span = 14) => {
    let bestI = hint, bd = 1e18;
    for (let j = -span; j <= span; j++) {
      const i = (hint + j + N * 4) % N, dx = x - px[i], dz = z - pz[i], d = dx * dx + dz * dz;
      if (d < bd) { bd = d; bestI = i; }
    }
    return bestI;
  };
  T.lateral = (x, z, i) => (x - px[i]) * (-tz[i]) + (z - pz[i]) * tx[i];
  T.point = (i, off, out) => { i = ((i % N) + N) % N; out.x = px[i] - tz[i] * off; out.z = pz[i] + tx[i] * off; return out; };
  T.heading = (i) => { i = ((i % N) + N) % N; return Math.atan2(-tx[i], -tz[i]); };
  return T;
}

// bande le long du tracé : fn(j, s) -> [ax,ay,az, bx,by,bz, ua,va, ub,vb]
function strip(T, fn) {
  const pos = [], uv = [], idx = [];
  for (let i = 0; i <= T.N; i++) {
    const v = fn(i % T.N, i * T.ds);
    pos.push(v[0], v[1], v[2], v[3], v[4], v[5]); uv.push(v[6], v[7], v[8], v[9]);
    if (i > 0) { const q = (i - 1) * 2; idx.push(q, q + 1, q + 2, q + 1, q + 3, q + 2); }
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3));
  g.setAttribute('uv', new THREE.Float32BufferAttribute(uv, 2));
  g.setIndex(idx); g.computeVertexNormals();
  return g;
}
const wall = (T, off, y0, y1, uScale, v0 = 0, v1 = 1) => strip(T, (j, s) => {
  const x = T.px[j] - T.tz[j] * off, z = T.pz[j] + T.tx[j] * off;
  return [x, y0, z, x, y1, z, s / uScale, v0, s / uScale, v1];
});
const flat = (T, o0, o1, y, uScale) => strip(T, (j, s) => [
  T.px[j] - T.tz[j] * o0, y, T.pz[j] + T.tx[j] * o0, T.px[j] - T.tz[j] * o1, y, T.pz[j] + T.tx[j] * o1, s / uScale, 0, s / uScale, 1]);

const ROAD_VERT = `uniform mat4 textureMatrix; varying vec4 vUv; varying vec3 vW; varying vec2 vT;
  void main(){ vUv = textureMatrix * vec4(position,1.); vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; vT = uv; gl_Position = projectionMatrix*viewMatrix*w; }`;
const ROAD_FRAG = SH_GLSL + `uniform sampler2D tDiffuse; uniform vec3 fogColor; uniform float fogDensity; uniform float half_; uniform float laneW; uniform float curbOn;
  uniform vec4 lamps; uniform vec3 amb; uniform vec3 curbCol; uniform vec3 offCol; uniform sampler2D regA; uniform sampler2D regB; uniform vec3 regO; uniform vec3 sunDir; uniform vec3 sunCol; uniform float wet; uniform float day; uniform float time; uniform float rainK; uniform float dry;
  varying vec4 vUv; varying vec3 vW; varying vec2 vT;
  float hash(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
  float noise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x), mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x), f.y); }
  float fbm(vec2 p){ float a=.5, s=0.; for(int i=0;i<3;i++){ s+=a*noise(p); p*=2.03; a*=.5; } return s; }
  // ronds de pluie : chaque case reçoit une goutte à un instant tiré au hasard, l'onde s'élargit puis s'éteint
  vec2 ripple(vec2 p, float sc, float t){ vec2 q = p*sc; vec2 id = floor(q); vec2 f = fract(q) - 0.5; float h = hash(id);
    vec2 o = (vec2(hash(id + 2.3), hash(id + 5.1)) - 0.5) * 0.5; float ph = fract(t*(0.8 + h*0.7) + h*7.0); vec2 d = f - o; float r = length(d) + 1e-4;
    float R = ph*0.48; float w = sin(clamp((r - R)*52.0, -3.1416, 3.1416)) * (1.0 - smoothstep(0.0, 0.09, abs(r - R))) * (1.0 - ph) * (1.0 - ph);
    return d / r * w; }
  void main(){
    vec3 toCam = cameraPosition - vW; float dist = length(toCam); vec3 V = toCam/dist;
    vec2 p = vW.xz; float ax = abs(vT.x); float s = vT.y;
    float pud = smoothstep(0.42, 0.62, fbm(p*0.16 + 7.3) + (wet - 1.0)*0.35) * (1.0 - 0.9*dry);
    // Filtrage selon la taille du pixel sur la chaussée.
    float footprint = max(fwidth(p.x), fwidth(p.y));
    float detail = 1.0 - smoothstep(0.012, 0.085, footprint);
    float grain = mix(0.5, noise(p*38.0), detail);
    float micro = fbm(p*vec2(5.0,2.2));
    float lx = abs(mod(ax + laneW*0.5, laneW) - laneW*0.5);
    float lane = (1. - smoothstep(0.055, 0.08, lx)) * step(ax, half_ - 2.0) * step(0.45, fract(s/9.0));
    float edge = 1. - smoothstep(0.08, 0.11, abs(ax - (half_-0.95)));
    float curb = step(half_-0.6, ax) * step(ax, half_) * curbOn;
    float cs = step(0.5, fract(s/3.2));
    float startBand = step(abs(s - 3.0), 0.9) * step(ax, half_-1.0) * curbOn;
    float chk = mod(floor(vT.x/0.6) + floor(s/0.6), 2.0);
    float paint = max(lane, edge) * (0.75 + 0.25*grain);
    vec3 albedo = mix(vec3(0.030,0.032,0.042), vec3(0.014,0.015,0.02), micro) + 0.012*grain;
    albedo *= mix(1.0, 2.6, day);
    // bitume sec de jour : gris clair légèrement chaud, granulats qui scintillent, zones polies par les pneus plus sombres
    float agg = noise(p*70.0), agg2 = noise(p*160.0 + 3.0);
    albedo = mix(albedo, albedo*vec3(1.35,1.3,1.22)*(0.82 + 0.36*agg) + vec3(0.02)*step(0.82, agg2), dry);
    albedo = mix(albedo, vec3(0.42,0.42,0.46), paint*0.9);
    albedo = mix(albedo, mix(vec3(0.02), vec3(0.5), chk), startBand);
    albedo = mix(albedo, mix(curbCol, vec3(0.45), cs), curb);
    float off = step(half_ + (curbOn > 0.5 ? 0.0 : (noise(p*0.7) - 0.5)*0.7 + (noise(p*3.1) - 0.5)*0.25), ax);   // routes de campagne : bord du bitume grignoté
    // usure : fissures, rustines de bitume, traces de gomme dans chaque voie
    float crack = smoothstep(0.03, 0.0, abs(noise(p*0.55+3.0)-0.5)) * smoothstep(0.5, 0.7, fbm(p*0.06));
    float patchK = step(0.88, hash(floor(p/vec2(3.4,7.5)) + 4.0));
    float lw2 = abs(mod(ax, laneW) - laneW*0.5);
    float rubber = exp(-pow((lw2 - 0.85)/0.4, 2.0)) * step(ax, half_ - 2.0) * (0.6 + 0.4*noise(vec2(vT.x*3.0, s*0.15)));
    float bare = (1.0 - paint) * (1.0 - curb) * (1.0 - startBand);
    albedo *= 1.0 - bare * (0.55*crack + 0.30*patchK + 0.32*rubber);
    vec3 offc = offCol;
    { vec2 ru = (p - regO.xy) / regO.z; vec4 rA = texture2D(regA, ru); float rC = texture2D(regB, ru).r;   // bas-côtés selon la région
      offc = mix(offc, vec3(0.50, 0.31, 0.19), rA.r); offc = mix(offc, vec3(0.62, 0.64, 0.68), rA.g*0.7); offc = mix(offc, vec3(0.30, 0.30, 0.32), rA.b); offc = mix(offc, vec3(0.58, 0.52, 0.40), rC*0.8); offc = mix(offc, offCol*0.7, rA.a*0.5); }
    albedo = mix(albedo, mix(offc*(0.8+0.4*grain), vec3(0.16,0.15,0.14)*(0.7+0.6*agg), (1.0 - curbOn)*0.55*(1.0 - smoothstep(half_ + 0.6, half_ + 2.2, ax))), off);   // gravier puis terre
    float rough = mix(0.55, 0.06, pud); rough = mix(rough, rough*0.55, patchK*bare); rough = mix(rough, 0.7, crack*bare*0.6); rough = mix(rough, 0.5, max(max(paint, startBand)*0.6, curb*0.7)); rough = mix(rough, 0.9, off); rough = mix(rough, max(rough, 0.78 - 0.25*rubber), dry*(1.0 - paint));
    vec2 uv = vUv.xy / vUv.w;
    vec2 nrm = vec2(noise(p*9.0+1.7)-.5, noise(p*9.0+8.1)-.5) + 0.6*detail*vec2(noise(p*31.)-.5, noise(p*31.+4.)-.5);
    float att = 1.0/(1.0+dist*0.035);
    if (rainK > 0.0) {
      // sous la pluie : bitume détrempé (plus sombre, plus lisse), film d'eau qui ruisselle, ronds de pluie qui font trembler les reflets
      float near = (1.0 - smoothstep(8.0, 70.0, dist)) * (1.0 - off);
      vec2 rip = vec2(0.0);
      if (near > 0.0) rip = ripple(p, 1.7, time) + 0.7*ripple(p + 13.7, 2.9, time*1.13);
      nrm += rip * rainK * near * (0.9 + 1.6*pud);
      nrm += vec2(noise(p*vec2(2.0,0.6) + vec2(0.0, time*1.8)) - 0.5) * 0.25 * rainK;   // film d'eau qui coule
      albedo *= mix(1.0, 0.55, rainK*(1.0 - off));
      rough *= mix(1.0, 0.5, rainK);
    }
    nrm *= 1.0 - smoothstep(0.07, 0.42, footprint);
    uv += nrm * (0.012 + 0.05*rough) * att;
    float spread = (0.010 + 0.085*rough) * (0.35 + 0.65*att);
    vec3 refl = vec3(0.); float wsum = 0.;
    for(int i=0;i<TAPS;i++){ float t = (float(i)-float(TAPS/2))/float(TAPS/2); float w = 1.-0.75*abs(t);
      refl += texture2D(tDiffuse, uv + vec2(0.35*nrm.x*t*spread, t*spread)).rgb * w; wsum += w; }
    refl /= wsum;
    // Film d'eau diélectrique, Fresnel de Schlick et microfacettes GGX.
    float film = clamp(max(pud, rainK) * (1.0-off), 0.0, 1.0);
    vec3 N = normalize(vec3(nrm.x*0.16, 1.0, nrm.y*0.16));
    float nv = clamp(dot(N,V), 0.001, 1.0);
    float nl = max(dot(N,sunDir), 0.0);
    float f0 = mix(0.045, 0.0204, film);
    float fres = f0 + (1.0-f0)*pow(1.0-nv,5.0);
    float gloss = (1.0-0.8*rough)*(1.0-off*0.9);
    float weight = clamp(fres*gloss*mix(0.22,1.0,max(wet,film)),0.0,1.0);
    float shd = ombreSoleil(vW, vec3(0.0, 1.0, 0.0));
    vec3 col = mix(albedo*(amb + sunCol*nl*0.85*shd), refl, weight);
    vec3 H = (V+sunDir) / max(length(V+sunDir),0.0001);
    float nh = clamp(dot(N,H),0.0,1.0);
    float a = max(0.065,rough*rough + 0.12*(1.0-detail));
    float denom = nh*nh*(a*a-1.0)+1.0;
    float distribution = a*a/(3.141593*denom*denom);
    float k = a*0.5;
    float vis = 0.25/(mix(nv,1.0,k)*mix(nl,1.0,k));
    float specF = f0+(1.0-f0)*pow(1.0-clamp(dot(V,H),0.0,1.0),5.0);
    col += sunCol*shd*(1.0-off)*min(4.0,nl*distribution*vis*specF);
    // Deux faisceaux de croisement, plus longs côté accotement.
    if (dot(lamps.zw,lamps.zw) > 0.5) {
      vec2 delta = p-lamps.xy;
      float ahead = dot(delta,lamps.zw);
      float side = dot(delta,vec2(-lamps.w,lamps.z));
      float range = 39.0 + 8.0*smoothstep(-1.0,2.0,side);
      float fade = smoothstep(1.6,3.8,ahead)*(1.0-smoothstep(range*0.68,range,ahead));
      float width = 0.85 + max(ahead,0.0)*0.20;
      float cone = 1.0-smoothstep(0.20,1.0,abs(abs(side)-0.68)/width);
      float power = fade*cone/(1.0+0.006*ahead*ahead);
      col += vec3(0.91,0.96,1.0)*power*(albedo*1.65 + vec3(0.32*paint));
    }
    float f = 1.0 - exp(-fogDensity*fogDensity*dist*dist);
    col = mix(col, fogColor, f);
    gl_FragColor = vec4(col, 1.);
    #include <tonemapping_fragment>
    #include <colorspace_fragment>
  }`;

// façade d'immeuble : 16 colonnes x 32 étages (1,5 m x 3,5 m par cellule).
// Trois textures dessinées ensemble : couleur (béton, vitres sombres), lumière des fenêtres, et brillance (vitres miroir, murs mats).
function facadeTex(palette, lit, wallCol) {
  const W = 512, H = 1024, cw = W / 16, ch = H / 32;
  const mk = () => { const c = document.createElement('canvas'); c.width = W; c.height = H; return c; };
  const cE = mk(), cA = mk(), cR = mk(), e = cE.getContext('2d'), a = cA.getContext('2d'), r = cR.getContext('2d');
  e.fillStyle = '#000'; e.fillRect(0, 0, W, H);
  a.fillStyle = wallCol; a.fillRect(0, 0, W, H);
  r.fillStyle = 'rgb(0,215,0)'; r.fillRect(0, 0, W, H);                       // vert = rugosité, bleu = métal
  for (let i = 0; i < 260; i++) { a.globalAlpha = rr(0.04, 0.16); a.fillStyle = rnd() < 0.5 ? '#000' : '#8a8a90'; const x = rr(0, W); a.fillRect(x, rr(0, H), rr(1, 4), rr(20, 220)); } // coulures
  a.globalAlpha = 0.35; a.fillStyle = '#000'; for (let y = 0; y < 32; y++) a.fillRect(0, y * ch, W, 2); for (let x = 0; x < 16; x += 4) a.fillRect(x * cw, 0, 2, H); a.globalAlpha = 1;
  const style = Math.floor(rnd() * 3);
  for (let y = 0; y < 32; y++) {
    const floorLit = rnd() < 0.18 ? 0.95 : (rnd() < 0.15 ? 0.08 : lit), floorCol = pick(palette);
    for (let x = 0; x < 16; x++) {
      const X = x * cw + (style === 1 ? 2 : 4), Y = y * ch + 5, WW = cw - (style === 1 ? 4 : 8), HH = ch - (style === 2 ? 15 : 11);
      a.fillStyle = '#070b12'; a.fillRect(X, Y, WW, HH);
      r.fillStyle = 'rgb(0,18,255)'; r.fillRect(X, Y, WW, HH);
      a.fillStyle = 'rgba(255,255,255,0.10)'; a.fillRect(X, Y + HH, WW, 2);                                   // appui de fenêtre
      a.fillStyle = '#1a1c22'; a.fillRect(X + WW / 2 - 1, Y, 2, HH);                                          // meneau
      if (rnd() > floorLit) { e.globalAlpha = 0.08; e.fillStyle = '#5a6aa0'; e.fillRect(X, Y, WW, HH); continue; }
      e.globalAlpha = rr(0.4, 1);
      const col = rnd() < 0.7 ? floorCol : pick(palette);
      const gr = e.createLinearGradient(0, Y, 0, Y + HH); gr.addColorStop(0, '#ffffff'); gr.addColorStop(0.25, col); gr.addColorStop(1, col);   // plafonnier en haut de la pièce
      e.fillStyle = gr; e.fillRect(X, Y, WW, HH);
      e.globalAlpha = 0.6; e.fillStyle = '#000';
      if (rnd() < 0.3) e.fillRect(X, Y, WW, HH * rr(0.25, 0.6));                                              // store
      if (rnd() < 0.3) e.fillRect(X + WW * rr(0.1, 0.6), Y + HH * 0.5, WW * 0.28, HH * 0.5);                  // meuble, silhouette
      e.fillRect(X + WW / 2 - 1, Y, 2, HH);
    }
  }
  e.globalAlpha = 1;
  const tex = (c, cs) => { const t = new THREE.CanvasTexture(c); t.colorSpace = cs; t.wrapS = t.wrapT = THREE.RepeatWrapping; t.anisotropy = 4; return t; };
  return { emis: tex(cE, THREE.SRGBColorSpace), alb: tex(cA, THREE.SRGBColorSpace), rm: tex(cR, THREE.NoColorSpace) };
}

// carte d'environnement capturée dans la scène elle-même (reflets sur les carrosseries)
export function captureEnv(renderer, scene, pos, size, hide, floorColor) {
  if (hide) hide.visible = false;
  const fake = new THREE.Mesh(new THREE.PlaneGeometry(600, 600), new THREE.MeshBasicMaterial({ color: floorColor }));
  fake.rotation.x = -Math.PI / 2; fake.position.set(pos.x, 0, pos.z); scene.add(fake);
  const crt = new THREE.WebGLCubeRenderTarget(size, { type: THREE.HalfFloatType });
  const cc = new THREE.CubeCamera(0.5, 2000, crt); cc.position.copy(pos); scene.add(cc);
  const tm = renderer.toneMapping; renderer.toneMapping = THREE.NoToneMapping;
  cc.update(renderer, scene);
  renderer.toneMapping = tm;
  const pm = new THREE.PMREMGenerator(renderer);
  const env = pm.fromCubemap(crt.texture).texture;
  scene.remove(fake); scene.remove(cc); if (hide) hide.visible = true;
  crt.dispose(); pm.dispose(); fake.geometry.dispose(); fake.material.dispose();
  return env;
}

const isNight = th => !th.jourVille && (th.env !== 'nature' || th.nuit);
export function skyDome(th) {
  const sun = th.sun ? `float sd = max(dot(d, ${v3(th.sun.dir)}), 0.0); c += ${v3(th.sun.col)} * (pow(sd, 1400.0)*9.0 + pow(sd, 60.0)*0.35 + pow(sd, 7.0)*0.14);` : '';
  const m = new THREE.Mesh(new THREE.SphereGeometry(1800, 24, 12), new THREE.ShaderMaterial({
    side: THREE.BackSide, fog: false, depthWrite: false,
    vertexShader: 'varying vec3 vP; void main(){ vP = position; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
    fragmentShader: `varying vec3 vP;
      const vec3 HOR = ${v3(th.sky[2])}; const vec3 MID = ${v3(th.sky[1])};
      float h21(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
      float vn(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f); return mix(mix(h21(i),h21(i+vec2(1,0)),f.x), mix(h21(i+vec2(0,1)),h21(i+vec2(1,1)),f.x), f.y); }
      float fb(vec2 p){ float a=.5, s=0.; for(int i=0;i<5;i++){ s+=a*vn(p); p=p*2.07+vec2(1.7,9.2); a*=.5; } return s*1.03; }
      void main(){ vec3 d = normalize(vP); float h = d.y;
        vec3 c = mix(HOR, MID, smoothstep(0.0,0.16,h)); c = mix(c, ${v3(th.sky[0])}, smoothstep(0.1,0.6,h));
        // nuages : champ de densité déformé (cumulus aux bords bourgeonnants), vu en perspective sur un plafond plat
        vec2 cp = d.xz/(max(d.y,0.0)+0.22)*1.35; vec2 wq = vec2(fb(cp*0.6+3.1), fb(cp*0.6+8.4));
        float den = fb(cp + wq*0.85);
        float cl = smoothstep(0.44, 0.80, den) * smoothstep(0.02, 0.26, h);
        ${th.sun ? `float sdc = max(dot(d, ${v3(th.sun.dir)}), 0.0);
        c += ${v3(th.sun.col)} * pow(sdc, 3.0) * 0.10;                                           // halo diffus autour du soleil
        c += ${v3(th.sun.col)} * pow(sdc, 10.0) * 0.28 * exp(-max(h, 0.0)*5.0);                      // diffusion de Mie : l'horizon s'embrase du côté du soleil
        c = mix(c, HOR*1.08 + vec3(0.03), exp(-max(h, 0.0)*22.0) * 0.45);                           // voile clair juste au-dessus de l'horizon
        // éclairage du nuage : on compare la densité ici et un peu plus loin vers le soleil (face éclairée claire, ventre gris bleuté)
        float den2 = fb(cp + wq*0.85 + ${v3(th.sun.dir)}.xz*0.16);
        float lit = clamp((den - den2)*5.0 + 0.55, 0.0, 1.0);
        vec3 bright = vec3(1.0)*${(th.cloud ?? 0.9).toFixed(2)} + ${v3(th.sun.col)}*0.18 + HOR*0.12, belly = HOR*0.42 + MID*0.30;
        vec3 cc = mix(belly, bright, lit) * (1.0 - 0.25*smoothstep(0.65, 0.95, den));
        cc += ${v3(th.sun.col)} * pow(sdc, 5.0) * 0.9 * (1.0 - smoothstep(0.35, 0.8, cl));        // liseré argenté : le bord fin du nuage s'illumine devant le soleil
        float cl2 = smoothstep(0.50, 0.85, fb(d.xz/(max(d.y,0.0)+0.4)*3.7 + 9.0)) * smoothstep(0.05, 0.4, h) * 0.5;
        c = mix(c, cc, clamp(cl*0.85 + cl2, 0.0, 0.92));` : `vec2 sp = floor(d.xz/max(0.2,d.y+0.3)*90.); c += step(0.9965, h21(sp)) * smoothstep(0.25,0.6,h) * vec3(0.9,0.95,1.0)*0.8*(1.-cl); c = mix(c, HOR*0.5 + MID*0.35, cl*0.6);`}
        ${sun}
        gl_FragColor = vec4(c,1.);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
      }`,
  }));
  m.frustumCulled = false;
  return m;
}

// Carte des distances à la route : grille de cases de `cell` m ; chaque case retient le point de la route le plus proche,
// propagé en deux passes (avant puis arrière, voisins compris). Lecture interpolée : continue et très rapide.
function distanceField(T, cx, cz, half, cell) {
  const n = Math.ceil(half * 2 / cell) + 1, x0 = cx - half, z0 = cz - half, near = new Int32Array(n * n).fill(-1), dist = new Float32Array(n * n);
  const d2 = (k, j) => { const x = x0 + (k % n) * cell, z = z0 + Math.floor(k / n) * cell, dx = x - T.px[j], dz = z - T.pz[j]; return dx * dx + dz * dz; };
  for (let j = 0; j < T.N; j++) { const ix = Math.round((T.px[j] - x0) / cell), iz = Math.round((T.pz[j] - z0) / cell);
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) { const X = ix + a, Z = iz + b; if (X < 0 || Z < 0 || X >= n || Z >= n) continue; const k = Z * n + X; if (near[k] < 0 || d2(k, j) < d2(k, near[k])) near[k] = j; } }
  const relax = (k, k2) => { const j = near[k2]; if (j >= 0 && (near[k] < 0 || d2(k, j) < d2(k, near[k]))) near[k] = j; };
  for (let pass = 0; pass < 2; pass++) {
    for (let z = 0; z < n; z++) for (let x = 0; x < n; x++) { const k = z * n + x; if (x > 0) relax(k, k - 1); if (z > 0) { relax(k, k - n); if (x > 0) relax(k, k - n - 1); if (x < n - 1) relax(k, k - n + 1); } }
    for (let z = n - 1; z >= 0; z--) for (let x = n - 1; x >= 0; x--) { const k = z * n + x; if (x < n - 1) relax(k, k + 1); if (z < n - 1) { relax(k, k + n); if (x < n - 1) relax(k, k + n + 1); if (x > 0) relax(k, k + n - 1); } }
  }
  for (let k = 0; k < n * n; k++) dist[k] = near[k] < 0 ? 1e4 : Math.sqrt(d2(k, near[k]));
  const nearIdx = (x, z) => { const ix = Math.min(n - 1, Math.max(0, Math.round((x - x0) / cell))), iz = Math.min(n - 1, Math.max(0, Math.round((z - z0) / cell))); return near[iz * n + ix]; };
  return Object.assign((x, z) => { const fx = Math.min(n - 1.001, Math.max(0, (x - x0) / cell)), fz = Math.min(n - 1.001, Math.max(0, (z - z0) / cell)), ix = Math.floor(fx), iz = Math.floor(fz), u = fx - ix, v = fz - iz, k = iz * n + ix;
    return (dist[k] * (1 - u) + dist[k + 1] * u) * (1 - v) + (dist[k + n] * (1 - u) + dist[k + n + 1] * u) * v; }, { nearIdx });
}

export function buildWorld(def, renderer, q) {
  let sunLight = null;   // soleil qui projette les ombres (jour seulement)
  const pois = [];       // monde ouvert : lieux affichés sur la carte (fermes, éoliennes, maisons)
  const sites = [];      // monde ouvert : festival et villages
  let REG = null;        // monde ouvert : régions (textures pour le sol, lecture côté JS)
  const grassReg = (x, z) => { const r = REG.at(x, z); const k = 1 - Math.max(r.desert, r.ville, r.montagne * 0.75, r.cote * 0.55) - r.foret * 0.3; return k < 0.25 ? 0 : k; };   // pas d'herbe haute dans le désert, en ville ; rase en montagne et sur la côte
  const inFest = (x, z) => { for (const S of sites) if (S.t === 'festival' && Math.hypot(x - S.x, z - S.z) < 114) return true; return false; };   // pas d'herbe sur l'esplanade
  const inSite = (x, z, m = 0) => { for (const S of sites) if (Math.hypot(x - S.x, z - S.z) < S.r + m) return true; return false; };
  let ground = null, lakeDepth = () => 0, lakeList = []; const solids = []; const setGround = (f) => { ground = f; };   // monde ouvert : hauteur du sol (x, z, distance à la route) et obstacles fixes [x, z, rayon]
  seed = 1337 + def.id.length * 7919 + def.pts.length * 104729;
  const th = def.theme, city = th.env !== 'nature';
  const T = makeTrack(def), HALF = T.half;
  const group = new THREE.Group();
  const disposables = [];
  const add = (geo, mat, layer1) => { const m = new THREE.Mesh(geo, mat); if (layer1) m.layers.set(1); group.add(m); disposables.push(geo, mat); return m; };
  const FOG = new THREE.Color(th.fog);
  const fog = new THREE.FogExp2(FOG, th.dens);
  if (isNight(th)) FOG.multiplyScalar(0.58);
  const sky = skyDome(isNight(th) ? { ...th, sky: th.sky.map((rgb,i) => rgb.map(x => x * [0.29,0.42,0.58][i])) } : th); group.add(sky); disposables.push(sky.geometry, sky.material);
  sky.renderOrder = -10;
  // le ciel est recentré sur la caméra juste avant d'être dessiné : quelle que soit la position (monde ouvert, longues routes), on reste dedans
  sky.onBeforeRender = (r, sc, cam) => { sky.position.set(cam.position.x, 0, cam.position.z); sky.updateMatrixWorld(); sky.modelViewMatrix.multiplyMatrices(cam.matrixWorldInverse, sky.matrixWorld); };
  sky.material.depthTest = false;
  const farFromTrack = (x, z, r) => { for (let i = 0; i < T.N; i += 3) { const dx = x - T.px[i], dz = z - T.pz[i]; if (dx * dx + dz * dz < r * r) return false; } return true; };
  let cx = 0, cz = 0, R = 0;
  for (let i = 0; i < T.N; i++) { cx += T.px[i]; cz += T.pz[i]; } cx /= T.N; cz /= T.N;
  for (let i = 0; i < T.N; i++) R = Math.max(R, Math.hypot(T.px[i] - cx, T.pz[i] - cz));
  const updaters = [];
  let bend = null;

  const stripeCol = city ? new THREE.Color(th.b).lerp(new THREE.Color(0xd8121e), 0.75) : new THREE.Color(0xd8121e);
  const stripeTex = canvasTex(64, 8, (g) => { g.fillStyle = hex(stripeCol); g.fillRect(0, 0, 32, 8); g.fillStyle = '#f2f2f2'; g.fillRect(32, 0, 32, 8); });
  disposables.push(stripeTex);

  // panneaux publicitaires (atlas 2x2), utilisés en ville et le long des circuits de campagne
  const A = hex(th.a), B = hex(th.b), C = hex(th.c);
  const atlas = canvasTex(1024, 512, (g) => {
    const cell = (i, fn) => { g.save(); g.translate((i % 2) * 512, Math.floor(i / 2) * 256); g.beginPath(); g.rect(0, 0, 512, 256); g.clip(); fn(); g.restore(); };
    cell(0, () => { const cols = [A, B, C, '#101840', '#ffffff']; for (let y = 0; y < 4; y++) for (let x = 0; x < 8; x++) for (let k = 0; k < 2; k++) {
      g.fillStyle = pick(cols); g.globalAlpha = rr(0.45, 1); g.beginPath(); const s = 64, X = x * s, Y = y * s;
      if (k) { g.moveTo(X, Y); g.lineTo(X + s, Y); g.lineTo(X, Y + s); } else { g.moveTo(X + s, Y + s); g.lineTo(X + s, Y); g.lineTo(X, Y + s); } g.fill(); } g.globalAlpha = 1; });
    const word = (txt, bg, fg, sub) => { g.fillStyle = bg; g.fillRect(0, 0, 512, 256); g.fillStyle = fg; g.font = 'italic 900 150px Arial, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(txt, 256, 112);
      g.fillStyle = sub; g.fillRect(40, 205, 432, 14); };
    cell(1, () => word('VOLT', '#05060f', A, B));
    cell(2, () => { const gr = g.createLinearGradient(0, 0, 512, 256); gr.addColorStop(0, B); gr.addColorStop(1, C); g.fillStyle = gr; g.fillRect(0, 0, 512, 256);
      g.fillStyle = '#05060f'; g.font = 'italic 900 150px Arial, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText('NOVA', 256, 128); });
    cell(3, () => { word('HYPR', '#05060f', '#ffffff', A); g.fillStyle = C; for (let i = 0; i < 9; i++) g.fillRect(20 + i * 54, 20, 30, 12); });
  }, { wrapS: THREE.ClampToEdgeWrapping, wrapT: THREE.ClampToEdgeWrapping });
  disposables.push(atlas);
  const adQuads = [];
  const flushAds = (bright) => {
    const geos = adQuads.map(a => {
      const g = new THREE.PlaneGeometry(a.pw, a.ph); const uv = g.attributes.uv;
      const u0 = (a.cell % 2) * 0.5, v0 = a.cell < 2 ? 0.5 : 0;
      for (let i = 0; i < 4; i++) uv.setXY(i, u0 + uv.getX(i) * 0.5, v0 + uv.getY(i) * 0.5);
      g.rotateY(a.ang); g.translate(a.cx, a.y + a.ph / 2, a.cz); return g;
    });
    if (geos.length) add(mergeGeometries(geos), new THREE.MeshBasicMaterial({ map: atlas, color: new THREE.Color(bright, bright, bright), side: THREE.DoubleSide }));
  };

  // portiques (départ + repères)
  const NEON = { a: new THREE.Color(th.a).multiplyScalar(3.2), b: new THREE.Color(th.b).multiplyScalar(3.0), c: new THREE.Color(th.c).multiplyScalar(3.4), w: new THREE.Color(th.lamp || 0xffffff).multiplyScalar(3.0) };
  const neonGeos = { a: [], b: [], c: [], w: [] };
  if (!T.libre) {
    const frames = [];
    const checker = canvasTex(256, 32, (g) => { for (let y = 0; y < 2; y++) for (let x = 0; x < 16; x++) { g.fillStyle = (x + y) % 2 ? '#fff' : '#06060a'; g.fillRect(x * 16, y * 16, 16, 16); } });
    const gantry = (i, start) => {
      const ang = Math.atan2(-T.tx[i], -T.tz[i]);
      for (const s of [-1, 1]) { const o = s * (HALF + 1.4); frames.push(box(0.7, 8.4, 0.7, T.px[i] - T.tz[i] * o, 4.2, T.pz[i] + T.tx[i] * o, ang)); }
      frames.push(box(HALF * 2 + 3.5, 0.5, 0.9, T.px[i], 8.4, T.pz[i], ang));
      frames.push(box(HALF * 2 + 3.5, 0.3, 0.6, T.px[i], 6.6, T.pz[i], ang));
      if (city) {
        neonGeos[start ? 'w' : 'c'].push(box(HALF * 2 + 3, 0.16, 0.16, T.px[i] + T.tx[i] * 0.5, 6.4, T.pz[i] + T.tz[i] * 0.5, ang));
        neonGeos[start ? 'a' : 'b'].push(box(HALF * 2 + 3, 0.16, 0.16, T.px[i] + T.tx[i] * 0.5, 8.75, T.pz[i] + T.tz[i] * 0.5, ang));
      } else if (!start) adQuads.push({ cx: T.px[i], cz: T.pz[i], y: 6.75, pw: HALF * 2 + 2, ph: 1.5, ang, cell: 1 + Math.floor(rnd() * 3) });
      if (start) {
        const g = new THREE.PlaneGeometry(HALF * 2 + 2, 1.5); g.rotateY(ang); g.translate(T.px[i] - T.tx[i] * 0.5, 7.5, T.pz[i] - T.tz[i] * 0.5);
        add(g, new THREE.MeshBasicMaterial({ map: checker, color: new THREE.Color(1.3, 1.3, 1.3), side: THREE.DoubleSide }));
      }
    };
    gantry(2, true);
    for (const f of [0.27, 0.52, 0.77]) gantry(Math.floor(T.N * f), false);
    add(mergeGeometries(frames), new THREE.MeshStandardMaterial({ color: city ? 0x15161f : 0x3a3d48, metalness: 0.9, roughness: 0.35 }));
    disposables.push(checker);
  }

  // chevrons à l'extérieur des virages
  if (!T.libre) {
    const chev = canvasTex(256, 64, (g, w, h) => {
      g.fillStyle = city ? '#02040c' : '#f4f4f4'; g.fillRect(0, 0, w, h); g.strokeStyle = city ? '#fff' : '#d8121e'; g.lineWidth = 13;
      for (let i = 0; i < 4; i++) { const x = 30 + i * 62; g.beginPath(); g.moveTo(x - 6, 8); g.lineTo(x + 22, 32); g.lineTo(x - 6, 56); g.stroke(); }
    });
    const geos = [];
    for (let i = 0; i < T.N; i += 4) {
      const kk = T.k[(i + 6) % T.N];
      if (Math.abs(kk) < 1 / 120) continue;
      const right = kk > 0, s = right ? -1 : 1;
      const o = s * (HALF + 0.5), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o;
      const g = new THREE.PlaneGeometry(7.4, 1.8); const uv = g.attributes.uv;
      if (right) for (let j = 0; j < 4; j++) uv.setX(j, 1 - uv.getX(j));
      g.rotateY(Math.atan2(-T.tx[i], -T.tz[i]) + (s > 0 ? -Math.PI / 2 : Math.PI / 2));
      g.translate(x, city ? 2.2 : 1.9, z); geos.push(g);
    }
    if (geos.length) add(mergeGeometries(geos), new THREE.MeshBasicMaterial({ map: chev, color: city ? new THREE.Color(th.c).lerp(new THREE.Color(0x2fa0ff), 0.4).multiplyScalar(3.0) : new THREE.Color(0.85, 0.85, 0.85), side: THREE.DoubleSide }));
    disposables.push(chev);
  }

  if (city) {
    // ================= VILLE NÉON =================
    const facades = th.win.map((p, i) => facadeTex(p, [0.6, 0.55, 0.5, 0.7][i], ['#2a2c38', '#34302f', '#1f2531', '#2c2a35'][i]));
    const bMats = facades.map(f => new THREE.MeshStandardMaterial({ map: f.alb, roughness: 1, metalness: 1, roughnessMap: f.rm, metalnessMap: f.rm, emissive: 0xffffff, emissiveMap: f.emis, emissiveIntensity: 1.3, envMapIntensity: 1.15 }));
    for (const f of facades) disposables.push(f.emis, f.alb, f.rm);
    const bGeos = [[], [], [], []], placed = [], shopGeos = [];
    const tower = (x, z, w, d, h, ang, mi) => {
      const g = new THREE.BoxGeometry(w, h, d); const uv = g.attributes.uv;
      const ou = Math.floor(rr(0, 16)) / 16, ov = Math.floor(rr(0, 32)) / 32;
      for (let f = 0; f < 6; f++) for (let i = 0; i < 4; i++) {
        const kk = f * 4 + i;
        if (f === 2 || f === 3) { uv.setXY(kk, 0.001, 0.001); continue; }
        uv.setXY(kk, Math.round(uv.getX(kk) * (f < 2 ? d : w) / 1.5) / 16 + ou, Math.round(uv.getY(kk) * h / 3.5) / 32 + ov);
      }
      g.rotateY(ang); g.translate(x, h / 2, z); bGeos[mi].push(g);
    };
    const building = (x, z, w, d, h, ang, faceSide) => {
      const mi = Math.floor(rnd() * 4);
      tower(x, z, w, d, h, ang, mi);
      let top = h;
      if (rnd() < 0.55) { const s = rr(0.55, 0.8), h2 = rr(8, 30); tower(x, z, w * s, d * s, h + h2, ang, mi); top = h + h2; }
      const ca = Math.cos(ang), sa = Math.sin(ang);
      const corner = (lx, lz) => [x + lx * ca + lz * sa, z - lx * sa + lz * ca];
      if (rnd() < 0.8) {
        const kk = pick(['a', 'b', 'c', 'a', 'b']);
        for (const [sx, sz] of [[1, 1], [1, -1], [-1, 1], [-1, -1]]) if (rnd() < 0.6) { const [qx, qz] = corner(sx * w / 2, sz * d / 2); neonGeos[kk].push(box(0.7, h, 0.7, qx, h / 2, qz, ang)); }
        if (rnd() < 0.6) neonGeos[pick(['a', 'b', 'c'])].push(box(w + 0.6, 0.8, d + 0.6, x, h - rr(0.5, 5), z, ang));
        if (rnd() < 0.4) neonGeos[pick(['a', 'b'])].push(box(w + 0.6, 0.6, d + 0.6, x, h * rr(0.3, 0.7), z, ang));
      }
      if (rnd() < 0.35) neonGeos.w.push(box(0.5, rr(8, 22), 0.5, x, top + 6, z));
      if (faceSide) {
        const g = new THREE.BoxGeometry(w + 0.5, 5.2, d + 0.5); const suv = g.attributes.uv; const o = Math.floor(rr(0, 4)) / 4;
        for (let f = 0; f < 6; f++) for (let i = 0; i < 4; i++) { const kk = f * 4 + i; if (f === 2 || f === 3) { suv.setXY(kk, 0.002, 0.002); continue; } suv.setX(kk, Math.round(suv.getX(kk) * (f < 2 ? d : w) / 6) / 4 + o); }
        g.rotateY(ang); g.translate(x, 2.6, z); shopGeos.push(g);
      }
      if (faceSide && rnd() < 0.5 && w > 16) {
        const pw = Math.min(w - 3, rr(11, 18)), ph = pw * 0.5, y = rr(9, Math.max(10, Math.min(24, h - ph)));
        const [qx, qz] = corner(-faceSide * (w / 2 + 0.25), 0);
        adQuads.push({ cx: qx, cz: qz, y, pw, ph, ang: ang + (faceSide > 0 ? -Math.PI / 2 : Math.PI / 2), cell: Math.floor(rnd() * 4) });
      }
    };
    const freeSpot = (x, z, r) => { for (const p of placed) { const dx = x - p[0], dz = z - p[1], r2 = (r + p[2]) * 0.92; if (dx * dx + dz * dz < r2 * r2) return false; } return true; };
    for (let row = 0; row < 2; row++) for (let i = 0; i < T.N; i += 9) for (const side of [-1, 1]) {
      const w = rr(18, 30), d = rr(16, 30), r = Math.hypot(w, d) / 2;
      const off = side * (HALF + 13 + w / 2 + row * 40 + rr(0, 8));
      const j = (i + Math.floor(rr(0, 6))) % T.N;
      const x = T.px[j] - T.tz[j] * off, z = T.pz[j] + T.tx[j] * off;
      if (!farFromTrack(x, z, HALF + 9 + r) || !freeSpot(x, z, r)) continue;
      building(x, z, w, d, rr(24, 60) + row * rr(20, 50) + (rnd() < 0.2 ? rr(40, 90) : 0), Math.atan2(-T.tx[j], -T.tz[j]) + Math.PI / 2, row === 0 ? side : 0);
      placed.push([x, z, r]);
    }
    for (let i = 0; i < 130; i++) {
      const a = rr(0, Math.PI * 2), rad = R * rr(0.0, 1) + rr(110, 430) * (rnd() < 0.5 ? 1 : 0.6);
      const x = cx + Math.cos(a) * rad, z = cz + Math.sin(a) * rad, w = rr(20, 36), d = rr(20, 36), r = Math.hypot(w, d) / 2;
      if (!farFromTrack(x, z, HALF + 60 + r) || !freeSpot(x, z, r)) continue;
      building(x, z, w, d, rr(70, 160) + (rnd() < 0.3 ? rr(60, 130) : 0), rr(0, 3.14), 0);
      placed.push([x, z, r]);
    }
    bGeos.forEach((gs, i) => { if (gs.length) add(mergeGeometries(gs), bMats[i]); });
    if (shopGeos.length) {
      const shopTex = canvasTex(1024, 128, (g) => {
        g.fillStyle = '#07070c'; g.fillRect(0, 0, 1024, 128);
        const signs = [A, B, C, '#ffffff'];
        for (let i = 0; i < 4; i++) {
          const X = i * 256, warm = rnd() < 0.5;
          const gr = g.createLinearGradient(0, 40, 0, 128); gr.addColorStop(0, warm ? '#ffd9a0' : '#bfe9ff'); gr.addColorStop(1, warm ? '#7a4a20' : '#20506a');
          g.fillStyle = gr; g.fillRect(X + 14, 42, 228, 80);
          g.fillStyle = 'rgba(0,0,0,0.55)'; for (let k = 0; k < 6; k++) g.fillRect(X + 24 + k * 37 + rr(-6, 6), 70 + rr(0, 20), rr(10, 22), 60);
          g.fillStyle = '#07070c'; g.fillRect(X + 86, 42, 5, 80); g.fillRect(X + 166, 42, 5, 80);
          g.fillStyle = signs[i]; g.fillRect(X + 22, 10, 212, 22);
          g.fillStyle = '#07070c'; for (let k = 0; k < 7; k++) g.fillRect(X + 34 + k * 27, 15, rr(10, 20), 12);
        }
      });
      add(mergeGeometries(shopGeos), new THREE.MeshBasicMaterial({ map: shopTex, color: new THREE.Color(1.15, 1.15, 1.15) }));
      disposables.push(shopTex);
    }
    flushAds(1.25);

    // glissières rayées, rail néon, grillage
    const barrierMat = new THREE.MeshStandardMaterial({ map: stripeTex, emissive: 0xffffff, emissiveMap: stripeTex, emissiveIntensity: 0.5, roughness: 0.35, metalness: 0.1, side: THREE.DoubleSide });
    const fenceTex = canvasTex(64, 64, (g) => {
      g.clearRect(0, 0, 64, 64); g.strokeStyle = '#fff'; g.lineWidth = 3.5;
      g.beginPath(); for (let i = -64; i < 128; i += 16) { g.moveTo(i, 0); g.lineTo(i + 64, 64); g.moveTo(i + 64, 0); g.lineTo(i, 64); } g.stroke();
    });
    const fenceMat = new THREE.MeshBasicMaterial({ map: fenceTex, alphaTest: 0.4, color: new THREE.Color(th.c).lerp(new THREE.Color(0x8890c0), 0.7).multiplyScalar(0.55), side: THREE.DoubleSide });
    disposables.push(fenceTex);
    const posts = [];
    for (const s of [-1, 1]) {
      add(wall(T, s * HALF, 0, 1.0, 7), barrierMat);
      add(flat(T, s * HALF, s * (HALF + 0.6), 1.0, 7), barrierMat);
      add(wall(T, s * (HALF + 0.6), 1.0, 4.3, 1.2, 0, 2.75), fenceMat, true);
      const nk = s < 0 ? 'a' : 'b';
      add(wall(T, s * (HALF - 0.02), 1.0, 1.16, 1), new THREE.MeshBasicMaterial({ color: NEON[nk], side: THREE.DoubleSide }));
      add(flat(T, s * (HALF - 0.02), s * (HALF + 0.14), 1.16, 1), new THREE.MeshBasicMaterial({ color: NEON[nk], side: THREE.DoubleSide }));
      add(wall(T, s * (HALF + 0.6), 4.3, 4.42, 1), new THREE.MeshBasicMaterial({ color: NEON[nk].clone().multiplyScalar(0.5), side: THREE.DoubleSide }));
      for (let i = 0; i < T.N; i += 4) { const off = s * (HALF + 0.62); posts.push(box(0.12, 4.4, 0.12, T.px[i] - T.tz[i] * off, 2.2, T.pz[i] + T.tx[i] * off)); }
    }
    // lampadaires, flaques et cônes de lumière
    const pools = [], poles = [], cones = [];
    for (let i = 0, n = 0; i < T.N; i += 17, n++) {
      const s = n % 2 ? 1 : -1, ang = Math.atan2(-T.tx[i], -T.tz[i]);
      const o = s * (HALF + 2.4);
      poles.push(box(0.22, 10, 0.22, T.px[i] - T.tz[i] * o, 5, T.pz[i] + T.tx[i] * o, ang));
      const o2 = s * (HALF + 0.8); poles.push(box(3.4, 0.18, 0.18, T.px[i] - T.tz[i] * o2, 10, T.pz[i] + T.tx[i] * o2, ang));
      const o3 = s * (HALF - 0.6), xl = T.px[i] - T.tz[i] * o3, zl = T.pz[i] + T.tx[i] * o3;
      neonGeos.w.push(box(1.1, 0.14, 0.5, xl, 9.88, zl, ang));
      const o4 = s * (HALF - 3.2); pools.push([T.px[i] - T.tz[i] * o4, T.pz[i] + T.tx[i] * o4]);
      const cone = new THREE.ConeGeometry(5.2, 9.8, 14, 1, true); cone.translate(xl, 4.9, zl); cones.push(cone);
    }
    add(mergeGeometries(poles.concat(posts)), new THREE.MeshStandardMaterial({ color: 0x1a1b28, metalness: 0.85, roughness: 0.4 }));
    const pt = canvasTex(64, 64, (g) => { const gr = g.createRadialGradient(32, 32, 0, 32, 32, 32); gr.addColorStop(0, 'rgba(255,255,255,0.55)'); gr.addColorStop(1, 'rgba(255,255,255,0)'); g.fillStyle = gr; g.fillRect(0, 0, 64, 64); });
    add(mergeGeometries(pools.map(([x, z]) => { const g = new THREE.PlaneGeometry(15, 15); g.rotateX(-Math.PI / 2); g.translate(x, 0.02, z); return g; })),
      new THREE.MeshBasicMaterial({ map: pt, color: new THREE.Color(th.lamp).multiplyScalar(0.16), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false }), true);
    add(mergeGeometries(cones), new THREE.MeshBasicMaterial({ color: new THREE.Color(th.lamp).multiplyScalar(0.014), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false, side: THREE.DoubleSide, fog: false }), true);
    disposables.push(pt);
    // palmiers
    if (th.palms) {
      const spots = [];
      for (let i = 0; i < T.N; i += 8) for (const s of [-1, 1]) if (rnd() < 0.7) {
        const o = s * (HALF + rr(4.2, 7)), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o;
        if (farFromTrack(x, z, HALF + 3.5)) spots.push([x, z]);
      }
      const parts = [];
      const trunk = new THREE.CylinderGeometry(0.16, 0.3, 9, 7, 5); const p = trunk.attributes.position;
      for (let i = 0; i < p.count; i++) { const t = (p.getY(i) + 4.5) / 9; p.setX(i, p.getX(i) + t * t * 0.9); }
      trunk.translate(0, 4.5, 0); parts.push(trunk.toNonIndexed());
      for (let i = 0; i < 13; i++) {
        const f = new THREE.PlaneGeometry(0.9, 4.6, 2, 6); const qp = f.attributes.position;
        for (let j = 0; j < qp.count; j++) { const t = (qp.getY(j) + 2.3) / 4.6, x = qp.getX(j); qp.setXYZ(j, x * (1 - t * 0.85), t * 4.6, -t * t * 2.4 - Math.abs(x) * 0.5); }
        f.rotateX(Math.PI / 2 - rr(0.5, 1.0)); f.rotateY(i / 13 * Math.PI * 2 + rr(-0.2, 0.2)); f.translate(0.9, 9, 0);
        parts.push(f.toNonIndexed());
      }
      const geo = mergeGeometries(parts); geo.computeVertexNormals();
      const mat = new THREE.MeshStandardMaterial({ color: 0x0c1a12, roughness: 0.7, side: THREE.DoubleSide, emissive: 0x040a07 });
      const im = new THREE.InstancedMesh(geo, mat, spots.length); const d = new THREE.Object3D();
      spots.forEach(([x, z], i) => { d.position.set(x, 0, z); d.rotation.y = rr(0, 6.28); const s = rr(0.85, 1.35); d.scale.set(s, s, s); d.updateMatrix(); im.setMatrixAt(i, d.matrix); });
      group.add(im); disposables.push(geo, mat);
    }
    for (const kk of Object.keys(neonGeos)) if (neonGeos[kk].length) add(mergeGeometries(neonGeos[kk]), new THREE.MeshBasicMaterial({ color: NEON[kk] }));
    // trottoirs : dalles de pierre mouillées, avec des flaques qui reflètent la ville
    const slabA = canvasTex(256, 256, (g) => { g.fillStyle = '#16171d'; g.fillRect(0, 0, 256, 256);
      for (let y = 0; y < 4; y++) for (let x = 0; x < 4; x++) { const v = 18 + rnd() * 16 | 0; g.fillStyle = `rgb(${v},${v},${v + 5})`; g.fillRect(x * 64 + 2, y * 64 + 2, 60, 60); }
      for (let i = 0; i < 700; i++) { g.fillStyle = rnd() < 0.5 ? 'rgba(0,0,0,0.25)' : 'rgba(120,120,140,0.10)'; g.fillRect(rr(0, 256), rr(0, 256), rr(1, 3), rr(1, 3)); } });
    const slabR = canvasTex(256, 256, (g) => { g.fillStyle = 'rgb(0,150,0)'; g.fillRect(0, 0, 256, 256);
      for (let i = 0; i < 9; i++) { const x = rr(0, 256), y = rr(0, 256), rad = rr(22, 60); const gr = g.createRadialGradient(x, y, rad * 0.3, x, y, rad); gr.addColorStop(0, 'rgba(0,14,0,1)'); gr.addColorStop(1, 'rgba(0,14,0,0)'); g.fillStyle = gr; g.fillRect(x - rad, y - rad, rad * 2, rad * 2); }
      g.fillStyle = 'rgb(0,200,0)'; for (let k = 0; k <= 4; k++) { g.fillRect(k * 64 - 1, 0, 3, 256); g.fillRect(0, k * 64 - 1, 256, 3); } }, { colorSpace: THREE.NoColorSpace });
    slabA.repeat.set(750, 750); slabR.repeat.set(750, 750); disposables.push(slabA, slabR);
    const ground = add(new THREE.PlaneGeometry(6000, 6000, 72, 72), new THREE.MeshStandardMaterial({ map: slabA, roughness: 1, roughnessMap: slabR, metalness: 0.0, envMapIntensity: 0.75, polygonOffset: true, polygonOffsetFactor: 2, polygonOffsetUnits: 8 }));
    ground.rotation.x = -Math.PI / 2; ground.position.set(cx, -0.1, cz); ground.renderOrder = -1; // découpé en dalles : un rectangle géant fausse la profondeur et passe devant la route
    // ville de jour : la lumière vient du ciel et du soleil au lieu des néons
    if (th.jourVille) { group.add(new THREE.HemisphereLight(new THREE.Color().fromArray(th.sky[1]), 0x3a3d46, 2.3)); const sl = new THREE.DirectionalLight(new THREE.Color().fromArray(th.sun.col), 3.0); sl.position.fromArray(th.sun.dir).multiplyScalar(100); group.add(sl); sunLight = sl; }
    else group.add(new THREE.HemisphereLight(new THREE.Color(th.c).lerp(new THREE.Color(0x8080ff), 0.5), 0x140820, 0.62));
    const key = new THREE.DirectionalLight(0xbfd0ff, th.jourVille ? 0.3 : 0.87); key.position.set(-6, 14, 8); group.add(key);
    const rim = new THREE.DirectionalLight(th.b, 1.4); rim.position.set(10, 6, -12); group.add(rim);
  } else {
    // ================= NATURE DE JOUR =================
    const gcol = new THREE.Color(th.ground);
    const sombre = th.nuit || th.rain ? 1 : 0, sunV = new THREE.Vector3().fromArray(th.sun.dir).normalize(), sunC = new THREE.Color().fromArray(th.sun.col).multiplyScalar((th.sunI ?? 2.6) * 0.5 * (sombre ? 1 : 1.18));
    const ambC = new THREE.Color().fromArray(th.sky[1]).lerp(new THREE.Color(0.75, 0.78, 0.8), sombre ? 0 : 0.35).multiplyScalar((th.ambI ?? 1.5) * (isNight(th) ? 0.62 : 1) * (sombre ? 1 : 0.78));
    const sol = th.sol;
    const gUni = () => ({ gc0: { value: new THREE.Color(sol.c[0]) }, gc1: { value: new THREE.Color(sol.c[1]) }, gc2: { value: new THREE.Color(sol.c[2]) }, gc3: { value: new THREE.Color(sol.c[3]) },
      sunDir: { value: sunV }, sunCol: { value: sunC }, amb: { value: ambC }, fogColor: { value: FOG }, fogDensity: { value: th.dens }, time: { value: 0 }, blanc: { value: th.blanc || 0 }, regA: { value: REG ? REG.texA : NOREG }, regB: { value: REG ? REG.texB : NOREG }, regO: { value: REG ? REG.o : new THREE.Vector3(0, 0, 1) }, ...SH });
    const timed = [];
    updaters.push((cam, dt, time) => { for (const m of timed) m.uniforms.time.value = time; });

    // --- relief : plat près de la piste, vallonné au-delà ---
    let distTrack = (x, z) => { let b = 1e18; for (let i = 0; i < T.N; i += 4) { const dx = x - T.px[i], dz = z - T.pz[i], d = dx * dx + dz * dz; if (d < b) b = d; } return Math.sqrt(b); };
    if (def.ouvert) distTrack = distanceField(T, cx, cz, R + 1100, R > 6000 ? 20 : 10);   // monde ouvert : carte des distances à la route (rapide et identique pour le décor et la voiture)
    // régions du monde ouvert : chaque point prend la région du point de route le plus proche, avec un fondu de ~700 m aux frontières
    if (def.ouvert && def.regions) {
      const n = 256, half = R + 1100, x0 = cx - half, z0 = cz - half, size = half * 2, cell = size / (n - 1), B = 0.012;
      const memb = (f, rg) => { const span = ((rg.f1 - rg.f0) % 1 + 1) % 1, a = ((f - rg.f0) % 1 + 1) % 1, inside = a < span;
        const d = inside ? Math.min(a, span - a) : Math.min(a - span, 1 - a), k = Math.min(1, d / B), sm = k * k * (3 - 2 * k); return inside ? 0.5 + 0.5 * sm : 0.5 - 0.5 * sm; };
      const byId = Object.fromEntries(def.regions.map(r => [r.id, r]));
      const keys = ['desert', 'montagne', 'ville', 'foret', 'cote'], W = keys.map(() => new Float32Array(n * n));
      const da = new Uint8Array(n * n * 4), db = new Uint8Array(n * n * 4);
      for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const k = j * n + i, idx = distTrack.nearIdx(x0 + i * cell, z0 + j * cell), f = (idx < 0 ? 0 : idx) / T.N;
        keys.forEach((key, c) => { W[c][k] = memb(f, byId[key]); });
        for (let c = 0; c < 4; c++) da[k * 4 + c] = Math.round(W[c][k] * 255); db[k * 4] = Math.round(W[4][k] * 255); db[k * 4 + 3] = 255; }
      const mk = (data) => { const t = new THREE.DataTexture(data, n, n, THREE.RGBAFormat); t.magFilter = THREE.LinearFilter; t.minFilter = THREE.LinearFilter; t.needsUpdate = true; disposables.push(t); return t; };
      const at = (x, z) => { const fx = Math.min(n - 1.001, Math.max(0, (x - x0) / cell)), fz = Math.min(n - 1.001, Math.max(0, (z - z0) / cell)), ix = Math.floor(fx), iz = Math.floor(fz), u = fx - ix, v = fz - iz, k = iz * n + ix;
        const o = {}; keys.forEach((key, c) => { const a = W[c]; o[key] = (a[k] * (1 - u) + a[k + 1] * u) * (1 - v) + (a[k + n] * (1 - u) + a[k + n + 1] * u) * v; }); return o; };
      const ofIdx = (i) => { const f = (((i % T.N) + T.N) % T.N) / T.N; let best = def.regions[0], bw = -1; for (const r of def.regions) { const w = memb(f, r); if (w > bw) { bw = w; best = r; } } return best; };
      REG = { texA: mk(da), texB: mk(db), o: new THREE.Vector3(x0, z0, size), at, ofIdx };
    }
    const amp = th.relief ?? 34;
    const regAmp = (x, z) => { if (!REG) return 1; const r = REG.at(x, z); return 1 + 2.6 * r.montagne + 0.5 * r.desert - 0.88 * r.ville - 0.4 * r.cote + 0.2 * r.foret; };
    const peaks = (x, z) => { const a = Math.abs(Math.sin(x * 0.0023 + Math.sin(z * 0.0011) * 2.0) * Math.cos(z * 0.0021 + 0.7)); return (1 - a) * (1 - a); };
    const hills = (x, z) => Math.sin(x * 0.0061 + 1.3) * Math.cos(z * 0.0053 + 0.4) * 0.5 + Math.sin(x * 0.013 + z * 0.011) * 0.28 + Math.sin(x * 0.031 - z * 0.027 + 2.0) * 0.1 + 0.55;
    const mer = th.mer;
    // monde ouvert : lacs creusés dans les prés (fond en cuvette, berges en pente douce) et petites bosses du terrain
    const lakes = [];
    if (def.ouvert) for (const [f, sd, r] of REG ? [[0.06, -1, 95], [0.13, 1, 110], [0.22, 1, 85], [0.29, -1, 130], [0.40, 1, 90]] : [[0.08, -1, 95], [0.24, 1, 85], [0.43, -1, 130], [0.62, 1, 90], [0.82, -1, 110]]) {
      const i = Math.floor(T.N * f), o = sd * (r + 120), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, t = Math.min(1, Math.max(0, (distTrack(x, z) - 34) / 240));
      lakes.push({ x, z, r, lvl: hills(x, z) * amp * t * t * (3 - 2 * t) - 0.6 });
    }
    // côte : la mer, un immense plan d'eau du côté extérieur du tour, plage à 90 m de la route
    if (REG) { const rg = def.regions.find(r => r.id === 'cote'), f = ((rg.f0 + rg.f1) / 2), i = Math.floor(T.N * f), r = 3000;
      const out = Math.hypot(T.px[i] - T.tz[i] * 10 - cx, T.pz[i] + T.tx[i] * 10 - cz) > Math.hypot(T.px[i] - cx, T.pz[i] - cz) ? 1 : -1, o = out * (r + 95);
      lakes.push({ x: T.px[i] - T.tz[i] * o, z: T.pz[i] + T.tx[i] * o, r, lvl: -0.7, mer: true }); }
    // monde ouvert : emplacements réservés au festival et aux villages, choisis avant le terrain (le festival est aplani) et avant les arbres
    if (def.ouvert) {
      const at = (f) => Math.round(f * T.N) % T.N, nearLake = (x, z, m) => lakes.some(L => Math.hypot(x - L.x, z - L.z) < L.r * 1.35 + m);
      { const i = at(0.015); let best = null;
        for (const side of [-1, 1]) { const off = side * (HALF + 150), x = T.px[i] - T.tz[i] * off, z = T.pz[i] + T.tx[i] * off; if (!best || !nearLake(x, z, 160)) { best = { side, x, z }; if (!nearLake(x, z, 160)) break; } }
        const ux = (best.x - T.px[i]), uz = (best.z - T.pz[i]), ul = Math.hypot(ux, uz);
        sites.push({ t: 'festival', nom: 'Festival Néon', i, side: best.side, x: best.x, z: best.z, r: 150, ux: ux / ul, uz: uz / ul }); }
      const VN = REG ? ['Saint-Aubin-des-Prés', 'Valcourt', 'Boisjoli', 'Les Granges-Hautes', 'Montfleury', 'Pierrefeu', 'Bellerive', 'Port-Azur'] : ['Saint-Aubin-des-Prés', 'Valcourt', 'Montfleury', 'Les Granges-Hautes', 'Bellerive', 'Rochemaure'];
      (REG ? [0.07, 0.125, 0.21, 0.28, 0.37, 0.45, 0.68, 0.75] : [0.17, 0.32, 0.47, 0.62, 0.77, 0.9]).forEach((f, n) => { const i = at(f); sites.push({ t: 'village', nom: VN[n], i, x: T.px[i], z: T.pz[i], r: 175 }); });
    }
    // le festival est posé sur un grand terre-plein au niveau de la route (fondu sur 80 m avec les collines)
    const flatFest = (x, z, h) => { for (const S of sites) if (S.t === 'festival') { const d = Math.hypot(x - S.x, z - S.z); if (d < S.r + 80) { const k = Math.min(1, Math.max(0, (S.r + 80 - d) / 80)); h = h * (1 - k * k * (3 - 2 * k)); } } return h; };
    const bump = (x, z) => (Math.sin(x * 0.9 + Math.sin(z * 0.37) * 2) * Math.sin(z * 0.83 + Math.sin(x * 0.29) * 2)) * 0.07 + Math.sin(x * 0.21 + z * 0.17) * 0.05;
    const lakeShape = (x, z, h) => { for (const L of lakes) { const dx = x - L.x, dz = z - L.z, d = Math.sqrt(dx * dx + dz * dz);
        if (L.mer) { if (d > L.r + 60) continue; const k = Math.min(1, (L.r + 60 - d) / 160), bottom = L.lvl - 0.4 - Math.min(6, (L.r - d) * 0.02); h = h + (Math.min(h, bottom) - h) * k * k * (3 - 2 * k); continue; }   // mer : plage en pente douce puis fond qui descend
        if (d > L.r * 1.35) continue;
        const u = d / L.r, bottom = L.lvl - 0.25 - 1.0 * Math.max(0, 1 - u * u), k = Math.min(1, Math.max(0, (L.r * 1.35 - d) / (L.r * 0.45))); h = h + (Math.min(h, bottom) - h) * k * k * (3 - 2 * k); } return h; };
    const heightAt = mer
      // côte : plage en pente douce jusqu'à la mer, quelques îles et caps au loin
      ? (x, z) => { const d = distTrack(x, z), t = Math.min(1, Math.max(0, (d - 60) / 300)), s = Math.min(1, Math.max(0, (d - 24) / 56));
          return (hills(x, z) - 0.72) * amp * t * t * (3 - 2 * t) - 8 * s * s * (3 - 2 * s); }
      : def.ouvert
      ? (x, z) => { const d = distTrack(x, z), t = Math.min(1, Math.max(0, (d - 34) / 240)); const ra = regAmp(x, z), mt = REG ? REG.at(x, z).montagne : 0; let h = (hills(x, z) * amp * ra + mt * peaks(x, z) * amp * 2.2 * Math.min(1, Math.max(0, (d - 150) / 500))) * t * t * (3 - 2 * t) + bump(x, z) * Math.min(1, Math.max(0, (d - 9) / 6)); h = lakes.length ? lakeShape(x, z, h) : h; return sites.length ? flatFest(x, z, h) : h; }
      : (x, z) => { const t = Math.min(1, Math.max(0, (distTrack(x, z) - 34) / 240)); return hills(x, z) * amp * t * t * (3 - 2 * t); };
    if (def.ouvert) ground = (x, z) => heightAt(x, z);
    else if (!mer) ground = (x, z, lat) => { const t = Math.min(1, Math.max(0, (Math.abs(lat) - 34) / 240)); return hills(x, z) * amp * t * t * (3 - 2 * t); };
    // profondeur d'eau sous un point (0 hors des lacs)
    lakeDepth = (x, z) => { for (const L of lakes) { const dx = x - L.x, dz = z - L.z; if (dx * dx + dz * dz < L.r * L.r * 1.2) return Math.max(0, L.lvl - heightAt(x, z)); } return 0; };
    lakeList = lakes;
    {
      const size = 2 * (R + 1050), seg = def.ouvert ? Math.min(Math.round(size / 12), q.terrain >= 170 ? 680 : q.terrain >= 140 ? 520 : 340) : q.terrain;   // monde ouvert : maillage fin (berges, bosses)
      const g = new THREE.PlaneGeometry(size, size, seg, seg); const p = g.attributes.position;
      for (let i = 0; i < p.count; i++) p.setZ(i, heightAt(cx + p.getX(i), cz - p.getY(i)));
      if (def.ouvert) {
        // la voiture et l'herbe lisent la hauteur des triangles réellement dessinés (et non la formule du relief) : plus jamais de roue
        // dans le sol dans un creux, ni de voiture qui flotte sur une bosse
        const cell = size / seg, n1 = seg + 1, H = new Float32Array(n1 * n1); for (let i = 0; i < H.length; i++) H[i] = p.getZ(i) - 0.1;
        setGround((x, z) => { const fx = Math.min(seg - 1e-3, Math.max(0, (x - cx + size / 2) / cell)), fy = Math.min(seg - 1e-3, Math.max(0, (z - cz + size / 2) / cell));
          const ix = Math.floor(fx), iy = Math.floor(fy), u = fx - ix, v = fy - iy, a = iy * n1 + ix, b = a + n1, d = a + 1, c2 = b + 1;
          return u + v < 1 ? H[a] + (H[d] - H[a]) * u + (H[b] - H[a]) * v : H[c2] + (H[b] - H[c2]) * (1 - u) + (H[d] - H[c2]) * (1 - v); });
      }
      g.computeVertexNormals();
      const mat = new THREE.ShaderMaterial({
        uniforms: Object.assign(gUni(), { kind: { value: sol.kind }, eau: { value: th.mer ? th.mer.niveau + 0.12 : -1e4 } }), polygonOffset: true, polygonOffsetFactor: 2, polygonOffsetUnits: 8,
        vertexShader: `varying vec3 vW; varying vec3 vN; void main(){ vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; vN = normalize(mat3(modelMatrix)*normal); gl_Position = projectionMatrix*viewMatrix*w; }`,
        fragmentShader: (q.lite ? '#define LQ\n' : '') + GROUND_GLSL + SH_GLSL + `uniform float kind; uniform float eau; uniform sampler2D regA; uniform sampler2D regB; uniform vec3 regO; varying vec3 vW; varying vec3 vN;
          void main(){
            if (vW.y < eau) discard;                       // sous la mer : seule l'eau est dessinée (sinon les deux se disputent l'écran au loin)
            vec2 p = vW.xz; vec3 toCam = cameraPosition - vW; float dist = length(toCam); vec3 V = toCam/dist;
            float field; vec3 alb = groundBase(p, field); float grassK = 0.0, col_snow_sparkle = 0.0;
            float near = exp(-dist/55.0), mid = exp(-dist/260.0);
            vec3 N = normalize(vN);
            if (kind < 0.5) {
              // herbe : touffes et trèfle à moyenne échelle, brins serrés de près, terre nue et roche dans les pentes,
              // sillons labourés dans les champs, fleurs en massifs, micro-relief éclairé
              float slope = 1.0 - clamp(N.y, 0.0, 1.0);
              float m3 = gn(p*0.55 + 4.0), m4 = gn(p*2.2 + 9.0), m5 = gn(p*7.5);
              alb *= mix(1.0, 0.82 + 0.36*m3, mid) * mix(1.0, 0.86 + 0.28*gn(p*1.3 + 17.0), exp(-dist/90.0)) * mix(1.0, 0.88 + 0.24*m4, exp(-dist/30.0));   // touffes à trois échelles
              // trèfle : petites plaques plus sombres et bleutées
              #ifndef LQ
              float clover = smoothstep(0.62, 0.78, gn(p*0.9 + 13.0)) * (1.0 - field);
              alb = mix(alb, alb*vec3(0.74, 0.92, 0.80), clover*0.6*mid);
              #endif
              // brins de près : stries fines, alternance de brins clairs (pointes) et d'ombre entre les tiges
              if (near > 0.03) { float streak = gn(p*vec2(31.0,29.0)) * gn(p.yx*vec2(47.0,53.0)+5.0);
                float tip = smoothstep(0.62, 0.9, gn(p*vec2(63.0, 59.0) + 2.0));
                alb *= mix(1.0, 0.52 + 1.4*streak, near); alb += vec3(0.05, 0.06, 0.02) * tip * near * (1.0 - field); }
              // champs : rangs labourés (terre brune dans les creux, chaume doré sur les crêtes), orientés selon la parcelle
              if (field > 0.01) { float fa = gh(floor(p*0.012)) * 3.1416, kindF = gh(floor(p*0.012) + 7.0); vec2 fd = vec2(cos(fa), sin(fa));
                float row = sin(dot(p, fd) * 2.6); float crest = smoothstep(-0.2, 0.7, row);
                // parcelles variées : labour brun sombre, chaume doré, jeunes pousses vertes en rangs
                vec3 soil = vec3(0.34, 0.25, 0.16) * (0.8 + 0.4*m5), stub = alb * (1.05 + 0.25*m5);
                if (kindF < 0.3) { soil *= 0.75; stub = vec3(0.40, 0.30, 0.20) * (0.9 + 0.2*m5); }
                else if (kindF > 0.72) stub = vec3(0.30, 0.46, 0.16) * (0.85 + 0.3*m5);
                float rowF = exp(-dist/60.0);   // au loin, les rangs se fondent en une teinte moyenne (pas de moiré)
                alb = mix(alb, mix(mix(soil, stub, 0.62), mix(soil, stub, crest), rowF), field * 0.85);
                N = normalize(N + vec3(fd.x, 0.0, fd.y) * cos(dot(p, fd) * 2.6) * 0.22 * field * rowF); }
              // terre nue : sentiers d'animaux et pentes raides où l'herbe s'use, puis roche affleurante
              float bare = max(smoothstep(0.18, 0.36, slope + (m3 - 0.5)*0.12), smoothstep(0.20, 0.13, gf(p*0.07 + 5.0)) * 0.35) * (1.0 - field);
              vec3 dirt = vec3(0.31, 0.24, 0.17) * (0.75 + 0.5*m4) * (0.85 + 0.3*m5*near);
              alb = mix(alb, dirt, bare * 0.85);
              float rock = smoothstep(0.34, 0.55, slope + (m3 - 0.5)*0.2);
              vec3 rockc = vec3(0.45, 0.44, 0.41) * (0.65 + 0.55*gn(p*1.1 + vW.y*0.6)) * (0.85 + 0.3*m5);
              alb = mix(alb, rockc, rock);
              // fleurs en massifs : coquelicots, marguerites, boutons d'or, bleuets, plus serrées par endroits
              float bed = smoothstep(0.58, 0.78, gf(p*0.035 + 21.0)) * (1.0 - field) * (1.0 - bare);
              if (near > 0.03) { vec2 fc = floor(p*3.2); float fh = gh(fc);
                float fl = step(1.0 - (0.006 + 0.07*bed), fh) * near * smoothstep(0.32, 0.12, length(fract(p*3.2) - 0.5));
                float fk = gh(fc + 3.0); vec3 fcol = fk < 0.35 ? vec3(0.85, 0.07, 0.04) : fk < 0.65 ? vec3(0.96, 0.95, 0.88) : fk < 0.85 ? vec3(0.96, 0.78, 0.10) : vec3(0.35, 0.45, 0.95);
                alb = mix(alb, fcol, fl); }
              // micro-relief : bosses de terre et touffes (normales tirées du bruit, plus marquées de près)
              #ifndef LQ
              { vec2 e = vec2(0.12, 0.0); float near2 = exp(-dist/30.0);
                float b0 = gn(p*0.32), bx = gn((p + e.xy*4.0)*0.32), bz = gn((p + e.yx*4.0)*0.32);   // bosses de 3 m, visibles de loin
                vec3 dn = vec3(b0 - bx, 0.0, b0 - bz) * 2.4 * mid;
                if (near2 > 0.03) { float h0 = gn(p*2.4), hx = gn((p + e.xy)*2.4), hz = gn((p + e.yx)*2.4); dn += vec3(h0 - hx, 0.0, h0 - hz) * 2.0 * near2; }   // fin : seulement de près (sinon moiré)
                if (near2 > 0.05) { float k0 = gn(p*9.0), kx = gn((p + e.xy*0.4)*9.0), kz = gn((p + e.yx*0.4)*9.0); dn += vec3(k0 - kx, 0.0, k0 - kz) * 1.4 * near2; }
                N = normalize(N + dn + vec3(gn(p*0.4)-0.5, 0.0, gn(p*0.4+9.0)-0.5)*0.25); }
              #else
              N = normalize(N + vec3(gn(p*0.4)-0.5, 0.0, gn(p*0.4+9.0)-0.5)*0.3);
              #endif
              grassK = (1.0 - bare*0.85) * (1.0 - rock) * (1.0 - field*0.6);
            } else if (kind < 1.5) {
              // sable : rides du vent, terre craquelée, cailloux
              float ph = (p.x*0.9 + p.y*0.35)*2.2 + gf(p*0.12)*9.0;
              float crack = smoothstep(0.035, 0.0, abs(gn(p*0.9)-0.5)) * smoothstep(0.45, 0.6, gf(p*0.05+4.0));
              float peb = step(0.975, gh(floor(p*5.0))) * near;
              alb *= 0.92 + 0.10*sin(ph)*mid + 0.28*(gn(p*24.0)-0.5)*near; alb *= 1.0 - 0.6*crack*mid; alb *= 1.0 - 0.45*peb;
              N = normalize(N + vec3(cos(ph), 0.0, 0.0)*0.16*mid);
            } else {
              // neige : congères bleutées, grain fin
              N = normalize(N + vec3(gn(p*0.6)-0.5, 0.0, gn(p*0.6+5.0)-0.5)*0.55);
              alb = mix(alb, alb*vec3(0.78,0.86,1.0), smoothstep(0.4, 0.7, gf(p*0.09)));
              alb *= 0.95 + 0.10*gn(p*14.0)*near;
            }
            // ---- régions du monde ouvert : sous-bois, neige de montagne, sable du désert, plage, béton de la ville ----
            { vec2 ru = (p - regO.xy) / regO.z; vec4 rA = texture2D(regA, ru); float rC = texture2D(regB, ru).r;
              float rDes = rA.r, rSnow = rA.g, rCity = rA.b, rFor = rA.a;
              if (rFor > 0.01) { vec3 litter = mix(vec3(0.17, 0.13, 0.08), vec3(0.24, 0.18, 0.10), gn(p*1.7)) * (0.8 + 0.3*gn(p*6.0));   // aiguilles et feuilles mortes
                vec3 moss = alb * vec3(0.50, 0.66, 0.42) * (0.85 + 0.3*gn(p*0.8));                                                    // mousse et herbe d'ombre
                alb = mix(alb, mix(moss, litter, smoothstep(0.58, 0.78, gn(p*0.35 + 3.0)) * 0.8), rFor * 0.9); grassK *= 1.0 - 0.4*rFor; }
              if (rC > 0.01) { float beach = smoothstep(2.2, 0.2, vW.y);                    // près de la mer : sable clair ; plus haut : herbe sèche des dunes
                vec3 sandL = vec3(0.86, 0.78, 0.60) * (0.9 + 0.12*gn(p*3.0)) * (1.0 - 0.06*sin((p.x*0.8 + p.y*0.3)*2.0 + gn(p*0.2)*6.0) * mid);
                vec3 dune = alb * vec3(1.25, 1.12, 0.70) + vec3(0.05, 0.04, 0.0);
                alb = mix(alb, mix(dune, sandL, beach), rC); grassK *= 1.0 - rC*beach; }
              if (rDes > 0.01) { float ph = (p.x*0.9 + p.y*0.35)*2.2 + gf(p*0.12)*9.0;
                vec3 sandD = mix(vec3(0.78, 0.46, 0.27), vec3(0.88, 0.60, 0.36), gf(p*0.02 + 5.0)) * (0.9 + 0.08*sin(ph)*mid + 0.18*(gn(p*24.0) - 0.5)*near);
                float crack = smoothstep(0.035, 0.0, abs(gn(p*0.9) - 0.5)) * smoothstep(0.45, 0.6, gf(p*0.05 + 4.0));
                sandD *= 1.0 - 0.45*crack*mid;
                float slopeD = 1.0 - clamp(normalize(vN).y, 0.0, 1.0);
                sandD = mix(sandD, vec3(0.55, 0.30, 0.18) * (0.75 + 0.4*gn(vec2(p.x + p.y, vW.y*2.0)*0.3)), smoothstep(0.25, 0.45, slopeD));   // falaises de grès en strates
                alb = mix(alb, sandD, rDes); grassK *= 1.0 - rDes; N = normalize(N + vec3(cos(ph), 0.0, 0.0)*0.12*mid*rDes); }
              if (rSnow > 0.01) { float hS = smoothstep(4.0, 30.0, vW.y + gn(p*0.05)*12.0);    // neige surtout en hauteur, herbe rase et roche en bas
                vec3 snowC = mix(vec3(0.86, 0.90, 0.97), vec3(0.97, 0.98, 1.0), gn(p*0.6)) * (0.95 + 0.08*gn(p*14.0)*near);
                float slopeS = 1.0 - clamp(normalize(vN).y, 0.0, 1.0);
                vec3 rockS = vec3(0.42, 0.42, 0.44) * (0.7 + 0.5*gn(p*1.1 + vW.y*0.5));
                vec3 alp = alb * vec3(0.85, 0.95, 0.80);
                vec3 mtn = mix(alp, snowC, hS); mtn = mix(mtn, rockS, smoothstep(0.32, 0.55, slopeS));
                alb = mix(alb, mtn, rSnow); grassK *= 1.0 - rSnow*hS;
                col_snow_sparkle = rSnow * hS * (1.0 - smoothstep(0.32, 0.55, slopeS)); }
              if (rCity > 0.01) { vec2 tl = floor(p / 3.0); float jt = step(0.92, max(fract(p.x/3.0), fract(p.y/3.0)));
                vec3 conc = vec3(0.50, 0.50, 0.52) * (0.85 + 0.25*gh(tl)) * (1.0 - 0.25*jt) * (0.9 + 0.15*gn(p*0.4));
                vec3 asph = vec3(0.16, 0.16, 0.18) * (0.85 + 0.3*gn(p*8.0));
                alb = mix(alb, mix(conc, asph, smoothstep(0.55, 0.7, gn(p*0.03 + 9.0))), rCity); grassK *= 1.0 - rCity; }
            }
            alb *= mix(0.5, 1.0, smoothstep(-0.6, 0.25, vW.y));                                // sable mouillé au bord de l'eau
            alb = mix(alb, vec3(0.86, 0.9, 0.96) * (0.92 + 0.12*gn(p*3.0)), blanc * smoothstep(0.2, 0.6, N.y + gn(p*0.3)*0.4));   // neige fraîche du blizzard
            float cs = smoothstep(0.48, 0.72, gf(p*0.0045 + vec2(time*0.012, time*0.007)));   // ombres des nuages
            float diff = mix(max(dot(N, sunDir), 0.0), max(dot(N, sunDir)*0.75 + 0.25, 0.0), grassK*0.6);   // l'herbe diffuse la lumière (éclairage enveloppant)
            float shd = ombreSoleil(vW, normalize(vN));
            float skyK = 0.45 + 0.55*clamp(N.y, 0.0, 1.0);                                       // lumière du ciel : moins dans les flancs et les creux
            float occ = mix(1.0, 0.72 + 0.28*gn(p*0.55 + 4.0), grassK * mid);                  // l'intérieur des touffes reste plus sombre
            vec3 col = alb * (amb*0.55*skyK*occ + sunCol * diff * 1.3 * (1.0 - 0.45*cs) * shd);
            // reflet satiné de l'herbe : au ras du regard et à contre-jour, les brins renvoient le ciel et le soleil
            float fres = pow(1.0 - max(dot(normalize(vN), V), 0.0), 5.0);
            col += (amb*0.10 + sunCol*0.12*shd*(1.0 - 0.45*cs)) * fres * grassK * alb * 4.0;
            col += sunCol * pow(max(dot(-V, sunDir), 0.0), 6.0) * 0.06 * grassK * shd * (0.5 + alb.g);
            if (col_snow_sparkle > 0.01) col += sunCol * pow(gh(floor(p*38.0) + floor(V.xz*9.0)), 40.0) * 2.0 * near * col_snow_sparkle * shd;   // paillettes de la neige
            if (kind > 1.5) { col += sunCol * pow(gh(floor(p*38.0) + floor(V.xz*9.0)), 40.0) * 2.5 * near; col += sunCol * pow(max(dot(reflect(-sunDir, N), V), 0.0), 24.0) * 0.22; }
            col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
            gl_FragColor = vec4(col, 1.0);
            #include <tonemapping_fragment>
            #include <colorspace_fragment>
          }`,
      });
      const ground = add(g, mat); ground.rotation.x = -Math.PI / 2; ground.position.set(cx, -0.1, cz); ground.renderOrder = -1; ground.frustumCulled = false;
      timed.push(mat);
    }
    if (mer) {
      // eau : houle en plusieurs trains de vagues, reflet du ciel selon l'angle (Fresnel), traînée du soleil et éclats
      const wm = new THREE.ShaderMaterial({
        uniforms: Object.assign(gUni(), { hor: { value: new THREE.Color().fromArray(th.sky[2]) }, mid: { value: new THREE.Color().fromArray(th.sky[1]) }, top: { value: new THREE.Color().fromArray(th.sky[0]) },
          deep: { value: new THREE.Color(mer.profond) }, sunRaw: { value: new THREE.Color().fromArray(th.sun.col) } }),
        vertexShader: `varying vec3 vW; void main(){ vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; gl_Position = projectionMatrix*viewMatrix*w; }`,
        fragmentShader: GROUND_GLSL + `uniform vec3 hor; uniform vec3 mid; uniform vec3 top; uniform vec3 deep; uniform vec3 sunRaw; varying vec3 vW;
          vec2 wave(vec2 p, vec2 d, float k, float a, float sp){ float ph = dot(d, p)*k + time*sp; return d * k * a * cos(ph); }
          void main(){
            vec2 p = vW.xz; vec3 toCam = cameraPosition - vW; float dist = length(toCam); vec3 V = toCam/dist;
            vec2 g = wave(p, vec2(0.80, 0.60), 0.090, 0.55, 1.10) + wave(p, vec2(-0.45, 0.89), 0.140, 0.32, 1.45)
                   + wave(p, vec2(0.97, -0.24), 0.310, 0.12, 2.10) + wave(p, vec2(-0.70, -0.71), 0.520, 0.06, 2.90);
            float e = 0.35; vec2 q = p*0.9 + vec2(time*0.6, time*0.35);                       // clapot fin
            g += vec2(gn(q + vec2(e,0.)) - gn(q - vec2(e,0.)), gn(q + vec2(0.,e)) - gn(q - vec2(0.,e))) * 0.55;
            vec2 q2 = p*3.1 - vec2(time*0.9, time*0.4);
            g += vec2(gn(q2 + vec2(e,0.)) - gn(q2 - vec2(e,0.)), gn(q2 + vec2(0.,e)) - gn(q2 - vec2(0.,e))) * 0.25 * exp(-dist/70.0);
            g *= (0.12 + 3.0*exp(-dist/140.0)) * mix(0.18, 1.0, smoothstep(0.03, 0.3, V.y));   // eau vue en rasant : vagues adoucies (sinon le reflet clignote)                                                      // pentes réalistes de près, eau plus lisse au loin (évite le scintillement)
            vec3 N = normalize(vec3(-g.x, 1.0, -g.y));
            vec3 R = reflect(-V, N); R.y = abs(R.y);
            vec3 sky = mix(hor, mid, smoothstep(0.0, 0.10, R.y)); sky = mix(sky, top, smoothstep(0.06, 0.4, R.y)) * 0.85;
            float sd = max(dot(R, sunDir), 0.0);
            sky += sunRaw * (pow(sd, 7.0)*0.35 + pow(sd, 60.0)*0.8);
            vec3 Nf = normalize(mix(vec3(0.0,1.0,0.0), N, 0.4));                                 // normale lissée pour le Fresnel
            float fres = min(0.02 + 0.98*pow(1.0 - max(dot(Nf, V), 0.0), 5.0), 0.62);
            vec3 body = deep * (0.45 + 0.55*max(dot(N, sunDir), 0.0)) + deep * amb * 0.25;
            body += vec3(0.05, 0.22, 0.20) * sunRaw * pow(max(dot(-V, sunDir), 0.0), 4.0) * max(g.x + g.y, 0.0) * 0.6;  // lumière à travers la crête des vagues
            vec3 col = mix(body, sky, fres);
            float nearW = exp(-dist/220.0);
            col += sunRaw * (pow(sd, 1100.0) * 40.0 * nearW + pow(sd, 240.0) * 2.5 * (0.3 + 0.7*nearW));   // éclats du soleil, adoucis au loin
            col += sunRaw * pow(max(dot(reflect(-V, vec3(0.0,1.0,0.0)), sunDir), 0.0), 60.0) * 0.9 * (1.0 - nearW);  // au loin : traînée continue vers le soleil
            float foam = smoothstep(0.62, 0.9, gn(p*0.6 + time*0.15) * gn(p*1.7 - time*0.2) * 2.2) * exp(-dist/120.0) * 0.25;
            col = mix(col, vec3(0.9)*(amb*0.5 + sunCol*0.6), foam);
            col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
            gl_FragColor = vec4(col, 1.0);
            #include <tonemapping_fragment>
            #include <colorspace_fragment>
          }`,
      });
      const wsz = 2 * (R + 3000);
      const water = add(new THREE.PlaneGeometry(wsz, wsz, 40, 40), wm); water.rotation.x = -Math.PI / 2; water.position.set(cx, mer.niveau, cz); water.frustumCulled = false;
      timed.push(wm);
    }
    // montagnes à l'horizon : trois chaînes de relief (bruit fractal), éclairées par le soleil, bleuies et voilées par la distance,
    // forêts sur les pentes basses, roche plus haut, neige sur les sommets des pays froids
    {
      const pos = [], idx = [], seg = 420, rows = 7;
      const nz = (x) => { let a = 0, f = 1, w = 1; for (let k = 0; k < 6; k++) { a += w * (Math.sin(x * f * 2.3 + k * 1.7) * 0.5 + Math.sin(x * f * 3.7 + k * 4.1) * 0.5); f *= 2.03; w *= 0.5; } return a; };
      for (let ring = 0; ring < 3; ring++) {
        const rad = R + 820 + ring * 520, H = (th.hillH || 120) * (0.8 + ring * 0.75), o = pos.length / 3;
        for (let i2 = 0; i2 <= seg; i2++) {
          const a = i2 / seg * Math.PI * 2;
          // crête : bruit fractal, avec des pics plus marqués (valeur absolue = arêtes)
          const ridge = Math.max(0.05, 0.42 + 0.35 * nz(a * 2 + ring * 5.3) + 0.25 * (1 - Math.abs(nz(a * 5 + ring * 2.1)))) * H;
          for (let r2 = 0; r2 <= rows; r2++) {
            const v = r2 / rows, h = ridge * Math.pow(v, 0.85) - 2 + amp * 0.5 * (1 - v), back = (1 - v) * 160;    // la pente descend vers la caméra
            const rr2 = rad - back + Math.sin(a * 13 + r2) * 12 * (1 - v);
            pos.push(cx + Math.cos(a) * rr2, h, cz + Math.sin(a) * rr2);
          }
          if (i2 < seg) for (let r2 = 0; r2 < rows; r2++) { const k2 = o + i2 * (rows + 1) + r2, n2 = k2 + rows + 1; idx.push(k2, n2, k2 + 1, k2 + 1, n2, n2 + 1); }
        }
      }
      const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setIndex(idx); g.computeVertexNormals();
      const cold = th.snowTop || (th.sol && th.sol.kind === 2), dry = th.sol && th.sol.kind === 1;
      const mm = new THREE.ShaderMaterial({ side: THREE.DoubleSide, fog: false,
        uniforms: Object.assign(gUni(), { rock: { value: new THREE.Color(th.hill) }, forest: { value: new THREE.Color(dry ? th.hill : th.ground).multiplyScalar(dry ? 0.9 : 0.55) }, top: { value: (th.hillH || 120) * 1.4 },
          snow: { value: cold ? 0.5 : (th.hillH || 0) > 250 ? 0.8 : 2.0 }, ctr: { value: new THREE.Vector2(cx, cz) } }),
        vertexShader: `varying vec3 vW; varying vec3 vN; void main(){ vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; vN = normalize(normal); gl_Position = projectionMatrix*viewMatrix*w; }`,
        fragmentShader: GROUND_GLSL + `uniform vec3 rock; uniform vec3 forest; uniform float top; uniform float snow; uniform vec2 ctr; varying vec3 vW; varying vec3 vN;
          void main(){
            vec3 N = dot(vN, vN) > 1e-4 ? normalize(vN) : vec3(0.0, 1.0, 0.0); vec2 p = vW.xz; float hN = vW.y / top;
            vec3 toCam = cameraPosition - vW; float dist = length(toCam);
            N = normalize(N + vec3(gn(p*0.02)-0.5, 0.0, gn(p*0.02+7.)-0.5)*0.9 + vec3(gn(p*0.09)-0.5, 0.0, gn(p*0.09+3.)-0.5)*0.4);   // ravines et arêtes
            float slope = 1.0 - abs(N.y);
            vec3 alb = mix(forest, rock, smoothstep(0.18, 0.55, hN + slope*0.4 + (gn(p*0.01)-0.5)*0.3));
            alb *= 0.8 + 0.4*gf(p*0.03);
            float sn = smoothstep(snow, snow + 0.12, hN + (gn(p*0.03)-0.5)*0.25 - slope*0.35);
            alb = mix(alb, vec3(0.92, 0.95, 1.0), sn);
            float diff = max(dot(N, sunDir), 0.0);
            vec3 col = alb * (amb*0.6 + sunCol * diff * 1.4);
            // perspective aérienne : plus c'est loin, plus c'est clair et bleuté (la couleur du brouillard)
            float air = 1.0 - exp(-dist / 1500.0), fg = 1.0 - exp(-fogDensity*fogDensity*dist*dist*0.35);
            col = mix(col, fogColor, clamp(max(air * 0.85, fg), 0.0, 1.0));
            if (!(col.r >= 0.0 && col.g >= 0.0 && col.b >= 0.0 && col.r < 1e4)) col = fogColor;   // garde-fou : jamais de pixel noir ou invalide
            gl_FragColor = vec4(col, 1.0);
            #include <tonemapping_fragment>
            #include <colorspace_fragment>
          }` });
      const m = add(g, mm); m.frustumCulled = false; m.renderOrder = -2;
    }

    // --- végétation ---
    // feuillage : des cartes couvertes de feuilles, éclairées comme une boule (normales sphériques), qui bougent au vent
    const leafTex = (pine, snow) => canvasTex(pine ? 256 : 512, pine ? 256 : 512, (g) => {
      g.clearRect(0, 0, 256, 256);
      if (pine) {
        for (let b = 0; b < 9; b++) { const x0 = rr(30, 226), y0 = rr(10, 60), len = rr(120, 190), ang = rr(-0.5, 0.5);
          for (let i = 0; i < 46; i++) { const t = i / 46, x = x0 + Math.sin(ang) * len * t, y = y0 + Math.cos(ang) * len * t, w = (1 - t * 0.6) * 26;
            g.strokeStyle = snow && rnd() < 0.3 ? '#eef4fa' : `rgb(${20 + rnd() * 25 | 0},${60 + rnd() * 50 | 0},${35 + rnd() * 25 | 0})`; g.lineWidth = 2.2;
            g.beginPath(); g.moveTo(x, y); g.lineTo(x - w, y + w * 0.7); g.moveTo(x, y); g.lineTo(x + w, y + w * 0.7); g.stroke(); } }
      } else {
        // bouquets de feuilles : chacun a sa teinte (jeunes pousses claires, feuilles d'ombre sombres), feuilles petites et nombreuses,
        // plus denses au centre, quelques brindilles, bord déchiqueté (le ciel passe entre les feuilles)
        const W = g.canvas.width, k = W / 256;
        for (let c = 0; c < 26; c++) {
          const cxp = W / 2 + (rnd() - 0.5) * W * 0.62 * Math.sqrt(rnd()) * 1.2, cyp = W / 2 + (rnd() - 0.5) * W * 0.62 * Math.sqrt(rnd()) * 1.2, cr = rr(28, 52) * k, hue = rnd();
          g.strokeStyle = 'rgba(60,45,30,0.8)'; g.lineWidth = 1.2 * k; g.beginPath(); g.moveTo(cxp, cyp + cr * 0.6); g.lineTo(cxp + rr(-8, 8) * k, cyp - cr * 0.3); g.stroke();
          for (let i = 0; i < 70; i++) { const ang = rnd() * 6.283, rad = cr * Math.pow(rnd(), 0.65), x = cxp + Math.cos(ang) * rad, y = cyp + Math.sin(ang) * rad * 0.85, s = rr(4, 8.5) * k;
            const sh = 1 - 0.5 * (y - cyp + cr) / (2 * cr);            // le haut du bouquet plus clair (lumière du ciel)
            const r = (50 + hue * 50) * sh + rnd() * 22, gg = (82 + hue * 66) * sh + rnd() * 30, b = (20 + hue * 18) * sh + rnd() * 12;
            g.save(); g.translate(x, y); g.rotate(rr(0, 6.28)); g.fillStyle = `rgb(${r | 0},${gg | 0},${b | 0})`;
            g.beginPath(); g.moveTo(-s, 0); g.quadraticCurveTo(0, -s * 0.55, s, 0); g.quadraticCurveTo(0, s * 0.55, -s, 0); g.fill();
            g.strokeStyle = 'rgba(0,0,0,0.18)'; g.lineWidth = 0.6 * k; g.beginPath(); g.moveTo(-s, 0); g.lineTo(s, 0); g.stroke(); g.restore(); }
        }
      }
    }, { wrapS: THREE.ClampToEdgeWrapping, wrapT: THREE.ClampToEdgeWrapping });
    const foliageMat = (tex, tint) => {
      const m = new THREE.ShaderMaterial({
        side: THREE.DoubleSide, uniforms: Object.assign(gUni(), { map: { value: tex }, tint: { value: new THREE.Color(tint) } }),
        vertexShader: `attribute float aAO; uniform float time; varying vec2 vU; varying vec3 vN; varying vec3 vWp; varying float vAO; varying float vK;
          void main(){ vU = uv; vAO = aAO; vec4 w = modelMatrix * instanceMatrix * vec4(position, 1.0);
            vK = fract(sin(dot(instanceMatrix[3].xz, vec2(12.9898, 78.233))) * 43758.5453);
            float sway = sin(time*1.3 + w.x*0.31 + w.y*0.7 + vK*6.0) + 0.5*sin(time*2.9 + w.z*0.5);
            w.xz += sway * 0.035 * position.y * (0.5 + aAO);
            vN = normalize(mat3(modelMatrix) * mat3(instanceMatrix) * normal); vWp = w.xyz; gl_Position = projectionMatrix * viewMatrix * w; }`,
        fragmentShader: SH_GLSL + `uniform float blanc; uniform sampler2D map; uniform vec3 tint; uniform vec3 sunDir; uniform vec3 sunCol; uniform vec3 amb; uniform vec3 fogColor; uniform float fogDensity;
          varying vec2 vU; varying vec3 vN; varying vec3 vWp; varying float vAO; varying float vK;
          void main(){ vec4 t = texture2D(map, vU); if (t.a < 0.5) discard;
            vec3 toCam = cameraPosition - vWp; float dist = length(toCam); vec3 V = toCam/dist;
            vec3 alb = t.rgb * tint * (0.8 + 0.45*vK);
            alb = mix(alb, vec3(0.88, 0.92, 0.98), blanc * 0.55 * smoothstep(-0.2, 0.6, normalize(vN).y));   // neige sur le haut des feuillages
            float l = dot(normalize(vN), sunDir)*0.5 + 0.5; l *= l;
            float back = pow(max(dot(-V, sunDir), 0.0), 3.0) * (1.0 - l);          // lumière qui traverse les feuilles à contre-jour
            float ao = mix(0.22, 1.0, smoothstep(0.15, 1.0, vAO));                    // l'intérieur de la couronne reste dans l'ombre
            float shd = ombreSoleil(vWp, normalize(vN)*0.6);
            vec3 col = alb * (amb*0.45 + sunCol*l*1.6*shd) * ao + alb * vec3(1.3,1.5,0.6) * sunCol * back * 0.6 * ao * (0.4 + 0.6*shd);
            col *= 0.92 + 0.16*fract(sin(dot(floor(vWp.xz*0.7 + vWp.y), vec2(12.9898, 78.233))) * 43758.5453);   // petites variations de teinte
            col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
            gl_FragColor = vec4(col, 1.0);
            #include <tonemapping_fragment>
            #include <colorspace_fragment>
          }`,
      });
      timed.push(m); disposables.push(m); return m;
    };
    const card = (w, h, cxl, cyl, czl, rx, ry, rz, center, radius) => {
      const g = new THREE.PlaneGeometry(w, h); g.rotateZ(rz); g.rotateX(rx); g.rotateY(ry); g.translate(cxl, cyl, czl);
      const p = g.attributes.position, n = g.attributes.normal, ao = new Float32Array(p.count);
      for (let i = 0; i < p.count; i++) { const dx = p.getX(i) - center[0], dy = p.getY(i) - center[1], dz = p.getZ(i) - center[2], l = Math.hypot(dx, dy, dz) || 1; n.setXYZ(i, dx / l, dy / l, dz / l); ao[i] = Math.min(1, l / radius); }
      g.setAttribute('aAO', new THREE.BufferAttribute(ao, 1)); return g;
    };
    const canopy = {
      feuillu: () => { const gs = [];
        for (const [bx, by, bz, br] of [[0, 6.4, 0, 2.6], [1.6, 5.2, 0.8, 2.0], [-1.5, 5.4, -0.7, 2.0], [0.3, 4.6, -1.6, 1.8], [-0.6, 4.4, 1.5, 1.7], [1.1, 7.2, -0.5, 1.6], [-1.0, 7.0, 0.6, 1.5]])
          for (let i = 0; i < 11; i++) { const a = rr(0, 6.28), e = rr(-0.5, 1.2), rad = br * rr(0.3, 0.85);
            gs.push(card(br * 1.25, br * 1.25, bx + Math.cos(a) * Math.cos(e) * rad, by + Math.sin(e) * rad, bz + Math.sin(a) * Math.cos(e) * rad, rr(-0.9, 0.9), rr(0, 6.28), rr(0, 6.28), [bx * 0.4, 5.6, bz * 0.4], 3.9)); }
        return mergeGeometries(gs); },
      palmier: () => { const gs = [];
        for (let i = 0; i < 13; i++) { const a = i / 13 * 6.283 + rr(-0.15, 0.15);
          gs.push(card(1.25, 4.8, 1.3 + Math.sin(a) * 1.9, 9.6 + rr(-0.3, 0.3), Math.cos(a) * 1.9, -1.1 - rr(0, 0.45), a, 0, [1.3, 10.3, 0], 3.2)); }
        return mergeGeometries(gs); },
      sapin: () => { const gs = [];
        for (let t = 0; t < 6; t++) { const y = 2.0 + t * 1.3, rad = 2.7 * (1 - t / 6.6);
          for (let k = 0; k < 6; k++) { const a = k / 6 * 6.283 + t * 0.5; gs.push(card(rad * 1.5, 2.3, Math.sin(a) * rad * 0.45, y, Math.cos(a) * rad * 0.45, -0.95, a, 0, [0, y + 0.8, 0], rad * 1.1)); } }
        return mergeGeometries(gs); },
    };
    const barkTex = canvasTex(64, 128, (g) => { g.fillStyle = '#4a3828'; g.fillRect(0, 0, 64, 128); for (let i = 0; i < 90; i++) { g.strokeStyle = rnd() < 0.5 ? '#2c2018' : '#6a5440'; g.lineWidth = rr(1, 3); const x = rr(0, 64); g.beginPath(); g.moveTo(x, rr(0, 128)); g.lineTo(x + rr(-3, 3), rr(0, 128)); g.stroke(); } });
    const trunkMat = new THREE.MeshStandardMaterial({ map: barkTex, roughness: 1, metalness: 0, envMapIntensity: 0.2 });
    const rockMat = noisy(new THREE.MeshStandardMaterial({ vertexColors: true, flatShading: true, roughness: 0.95, metalness: 0, envMapIntensity: 0.25 }), 1.7, 0.45);
    disposables.push(barkTex, trunkMat, rockMat);
    const solid = {
      feuillu: () => { const parts = [new THREE.CylinderGeometry(0.2, 0.46, 5.2, 9).translate(0, 2.6, 0), new THREE.CylinderGeometry(0.34, 0.6, 0.6, 9).translate(0, 0.25, 0)];   // tronc évasé au pied
        for (const [rz, ry, len, y] of [[-0.7, 0.3, 2.4, 4.0], [0.75, 3.4, 2.2, 4.1], [-0.55, 1.9, 2.0, 4.8], [0.6, 5.0, 2.0, 4.9], [-0.35, 4.2, 1.8, 5.6], [0.4, 0.9, 1.7, 5.7]]) {
          const b = new THREE.CylinderGeometry(0.06, 0.15, len, 6); b.translate(0, len / 2, 0); b.rotateZ(rz); b.rotateY(ry); b.translate(0, y - 0.6, 0); parts.push(b); }
        return mergeGeometries(parts); },
      sapin: () => new THREE.CylinderGeometry(0.12, 0.34, 9.4, 6).translate(0, 4.7, 0),
      palmier: () => { const g = new THREE.CylinderGeometry(0.17, 0.3, 10, 8, 10); const p = g.attributes.position;
        for (let i = 0; i < p.count; i++) { const t = (p.getY(i) + 5) / 10; p.setX(i, p.getX(i) + t * t * 1.3); const r2 = 1 + 0.12 * Math.abs(Math.sin(t * 60)); p.setX(i, p.getX(i) * 1); p.setZ(i, p.getZ(i) * r2); }
        return g.translate(0, 5, 0); },
      cactus: () => mergeGeometries([colored(new THREE.CylinderGeometry(0.42, 0.48, 5, 10).translate(0, 2.5, 0), 0x3d7a3a), colored(new THREE.SphereGeometry(0.42, 10, 6).translate(0, 5, 0), 0x468a40),
        colored(new THREE.CylinderGeometry(0.28, 0.28, 1.6, 8).rotateZ(Math.PI / 2).translate(0.9, 2.6, 0), 0x3d7a3a), colored(new THREE.CylinderGeometry(0.28, 0.28, 1.8, 8).translate(1.6, 3.4, 0), 0x468a40),
        colored(new THREE.CylinderGeometry(0.26, 0.26, 1.3, 8).rotateZ(Math.PI / 2).translate(-0.8, 1.8, 0), 0x3d7a3a), colored(new THREE.CylinderGeometry(0.26, 0.26, 1.4, 8).translate(-1.4, 2.4, 0), 0x468a40)]),
      rocher: () => { const g = new THREE.IcosahedronGeometry(2, 1); const p = g.attributes.position; for (let i = 0; i < p.count; i++) { const k = 0.75 + 0.5 * Math.abs(Math.sin(p.getX(i) * 3.1 + p.getY(i) * 2.3 + p.getZ(i) * 4.7)); p.setXYZ(i, p.getX(i) * k * 1.4, p.getY(i) * k * 0.9, p.getZ(i) * k * 1.1); } return colored(g.translate(0, 0.8, 0), th.rock || 0x777a80); },
    };
    const shTex = canvasTex(64, 64, (g) => { const gr = g.createRadialGradient(32, 32, 2, 32, 32, 32); gr.addColorStop(0, 'rgba(0,0,0,0.75)'); gr.addColorStop(0.6, 'rgba(0,0,0,0.45)'); gr.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = gr; g.fillRect(0, 0, 64, 64); });
    const shGeo = new THREE.PlaneGeometry(1, 1).rotateX(-Math.PI / 2), shMat = new THREE.MeshBasicMaterial({ map: shTex, transparent: true, depthWrite: false, opacity: (th.ombre ?? 0.6) * (q.shadow ? 0.4 : 1) });   // avec les vraies ombres, la tache ne sert plus que d'occlusion au pied
    disposables.push(shTex, shGeo, shMat);
    const d = new THREE.Object3D(), sunAng = Math.atan2(sunV.x, sunV.z), sunLen = Math.min(3.2, 1 / Math.max(0.2, sunV.y / Math.hypot(sunV.x, sunV.z)));
    const floreK = q.terrain >= 170 ? 1.6 : q.terrain >= 140 ? 1.2 : 0.7;     // plus d'arbres quand l'appareil le permet
    const farCull = [], farD = q.lite ? 2200 : 3400;   // au-delà, les blocs d'arbres sont masqués (perdus dans la brume)
    updaters.push((cam) => { for (const m of farCull) { const c = m.boundingSphere.center; m.visible = Math.hypot(c.x - cam.position.x, c.z - cam.position.z) - m.boundingSphere.radius < farD; } });
    for (const [kind, count0, near, farD, s0, s1, onlyReg] of th.flore) {
      const rgOnly = onlyReg && REG ? def.regions.find(r => r.id === onlyReg) : null; if (onlyReg && !rgOnly) continue;
      const count = Math.round(count0 * floreK);
      const spots = [];
      for (let t = 0; t < count * (REG ? 6 : 3) && spots.length < count; t++) {
        const i = rgOnly ? Math.floor((((rgOnly.f0 + rnd() * ((((rgOnly.f1 - rgOnly.f0) % 1) + 1) % 1)) % 1)) * T.N) : Math.floor(rnd() * T.N), side = rnd() < 0.5 ? -1 : 1, off = side * (HALF + near + Math.pow(rnd(), rgOnly ? 1.2 : 1.6) * farD);
        const x = T.px[i] - T.tz[i] * off, z = T.pz[i] + T.tx[i] * off;
        if ((def.ouvert ? distTrack(x, z) < HALF + near - 1 : !farFromTrack(x, z, HALF + near - 1)) || inSite(x, z, 12)) continue;   // pas d'arbre dans les villages ni au festival
        if (REG) { const r = REG.at(x, z), pr = 1 - r.desert - r.montagne - r.ville - r.foret - r.cote;   // chaque essence pousse dans ses régions
          const A = { feuillu: [0.55, 0, 0.12, 0.05, 1, 0.15], sapin: [0.06, 0, 1, 0, 0.75, 0], rocher: [0.3, 1, 1, 0, 0.3, 0.35], cactus: [0, 1, 0, 0, 0, 0], palmier: [0, 0.04, 0, 0.2, 0, 1] }[kind] || [1, 1, 1, 1, 1, 1];
          const acc = rgOnly ? r[rgOnly.id] * 1.2 : A[0] * pr + A[1] * r.desert + A[2] * r.montagne + A[3] * r.ville + A[4] * r.foret + A[5] * r.cote; if (rnd() > acc) continue; }
        const hy = heightAt(x, z); if ((mer && hy < (kind === 'rocher' ? -3 : 0.15)) || lakeDepth(x, z) > 0) continue;   // pas d'arbre dans l'eau
        spots.push([x, z, hy, rr(s0, s1), rr(0, 6.28)]);
      }
      const rad = kind === 'rocher' ? 1.9 : kind === 'cactus' ? 0.6 : kind === 'palmier' ? 0.45 : 0.55;
      for (const sp of spots) solids.push([sp[0], sp[1], rad * sp[3]]);
      // grand monde : les arbres sont rangés par blocs de 1,6 km (chaque bloc est écarté s'il est hors champ ou trop loin)
      const CH = def.ouvert && R > 6000 ? 1600 : 1e9, chunks = new Map();
      spots.forEach((sp, i) => { const k = Math.floor(sp[0] / CH) + ',' + Math.floor(sp[1] / CH); if (!chunks.has(k)) chunks.set(k, []); chunks.get(k).push(sp); });
      const place = (geo, mat, setM) => { geo.computeVertexNormals && !geo.attributes.aAO && geo.computeVertexNormals(); disposables.push(geo); const out = [];
        for (const list of chunks.values()) { const im = new THREE.InstancedMesh(geo, mat, list.length);
          list.forEach((sp, i) => { (setM || ((sp2) => { const [x, z, y, s, a] = sp2; d.position.set(x, y - 0.15, z); d.rotation.set(0, a, 0); d.scale.set(s, s, s); }))(sp); d.updateMatrix(); im.setMatrixAt(i, d.matrix); });
          im.computeBoundingSphere(); group.add(im); out.push(im); if (CH < 1e8) farCull.push(im); }
        return out; };
      if (!spots.length) continue;
      place(solid[kind](), kind === 'feuillu' || kind === 'sapin' || kind === 'palmier' ? trunkMat : rockMat);
      if (canopy[kind]) { const tex = leafTex(kind !== 'feuillu', kind === 'sapin' && th.snowTop); disposables.push(tex); const leaves = place(canopy[kind](), foliageMat(tex, kind === 'sapin' ? (th.snowTop ? 0xdfe6e8 : 0xd0e0c8) : kind === 'palmier' ? 0xc8e8a0 : th.feuille ? new THREE.Color().fromArray(th.feuille) : 0xffffff));
        // ombre des feuillages : découpée selon la texture des feuilles (et non des cartes carrées)
        const ldm = new THREE.MeshDepthMaterial({ depthPacking: THREE.RGBADepthPacking, map: tex, alphaTest: 0.5, side: THREE.DoubleSide }); disposables.push(ldm); for (const lv of leaves) { lv.customDepthMaterial = ldm; lv.userData.caster = true; } }
      // ombres portées au sol, allongées à l'opposé du soleil
      const w0 = kind === 'cactus' ? 2.2 : kind === 'rocher' ? 5.5 : kind === 'palmier' ? 6 : 7.5;
      for (const sh of place(shGeo, shMat, ([x, z, y, s]) => { const L = w0 * s * (1 + sunLen * 0.45), ox = -Math.sin(sunAng) * L * 0.3, oz = -Math.cos(sunAng) * L * 0.3;
        d.position.set(x + ox, heightAt(x + ox, z + oz) + 0.0, z + oz); d.rotation.set(0, sunAng, 0); d.scale.set(w0 * s, 1, L); })) { sh.layers.set(1); sh.renderOrder = 1; }
    }

    // --- bords de route ---
    if (def.ouvert) {
      // ---------- monde ouvert : lacs, fermes, bottes de foin, éoliennes ----------
      const rnd2 = (() => { let s2 = 4242; return () => { s2 = (s2 * 16807) % 2147483647; return s2 / 2147483647; }; })();
      // eau des lacs : ciel reflété (Fresnel), rides du vent, éclats du soleil, bord qui s'éclaircit sur la berge
      const lakeMat = new THREE.ShaderMaterial({ transparent: true, depthWrite: false,
        uniforms: Object.assign(gUni(), { hor: { value: new THREE.Color().fromArray(th.sky[2]) }, mid: { value: new THREE.Color().fromArray(th.sky[1]) }, deep: { value: new THREE.Color(0x10303a) }, sunRaw: { value: new THREE.Color().fromArray(th.sun.col) } }),
        vertexShader: 'varying vec3 vW; void main(){ vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; gl_Position = projectionMatrix*viewMatrix*w; }',
        fragmentShader: GROUND_GLSL + `uniform vec3 hor; uniform vec3 mid; uniform vec3 deep; uniform vec3 sunRaw; varying vec3 vW;
          void main(){ vec2 p = vW.xz; vec3 toCam = cameraPosition - vW; float dist = length(toCam); vec3 V = toCam / dist;
            float e = 0.3; vec2 q = p*0.7 + vec2(time*0.35, time*0.2), q2 = p*2.3 - vec2(time*0.5, time*0.15);
            vec2 g = vec2(gn(q + vec2(e,0.)) - gn(q - vec2(e,0.)), gn(q + vec2(0.,e)) - gn(q - vec2(0.,e))) * 0.35 + vec2(gn(q2 + vec2(e,0.)) - gn(q2 - vec2(e,0.)), gn(q2 + vec2(0.,e)) - gn(q2 - vec2(0.,e))) * 0.15;
            vec3 N = normalize(vec3(-g.x, 1.0, -g.y)); vec3 R2 = reflect(-V, N); R2.y = abs(R2.y);
            vec3 sky = mix(hor, mid, smoothstep(0.0, 0.25, R2.y));
            float fres = 0.03 + 0.97*pow(1.0 - max(dot(N, V), 0.0), 5.0);
            vec3 col = mix(deep * (amb*0.35 + sunCol*0.25), sky, fres);
            col += sunRaw * pow(max(dot(R2, sunDir), 0.0), 400.0) * 6.0;
            col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
            gl_FragColor = vec4(col, 0.92);
            #include <tonemapping_fragment>
            #include <colorspace_fragment>
          }` });
      timed.push(lakeMat); disposables.push(lakeMat);
      for (const L of lakes) { const w = add(new THREE.CircleGeometry(L.r * (L.mer ? 1.02 : 1.25), L.mer ? 160 : 64).rotateX(-Math.PI / 2), lakeMat); w.position.set(L.x, L.lvl, L.z); w.renderOrder = 3; }
      // emplacement libre : sur la terre ferme, loin de la route, des lacs et des autres bâtiments
      const placed = [];
      const trees0 = solids.slice();
      const freeAt = (x, z, r) => { if (inSite(x, z, r + 10)) return false; if (distTrack(x, z) < 22 + r || lakeDepth(x, z) > 0) return false; if (r > 4) for (const o of trees0) if (Math.abs(x - o[0]) < r + 2 && Math.abs(z - o[1]) < r + 2) return false; for (const L of lakes) if (Math.hypot(x - L.x, z - L.z) < L.r * 1.4 + r) return false; for (const o of placed) if (Math.hypot(x - o[0], z - o[1]) < o[2] + r) return false; return true; };
      const spotNear = (f, latMin, latMax, r) => { for (let k = 0; k < 40; k++) { const i = Math.floor(((f + (rnd2() - 0.5) * 0.04) % 1 + 1) % 1 * T.N), sd = rnd2() < 0.5 ? -1 : 1, o = sd * (latMin + rnd2() * (latMax - latMin));
        const x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o; if (freeAt(x, z, r)) return [x, z, Math.atan2(-T.tx[i], -T.tz[i])]; } return null; };
      const stone = [], roofs = [], wood = [], bales = [], dark = [], white = [];
      // une maison de ferme : murs en pierre claire, toit de tuiles à deux pans, volets, cheminée
      const house = (x, z, a, w, d, h, barn) => {
        const y = Math.min(heightAt(x - w / 2, z), heightAt(x + w / 2, z), heightAt(x, z - d / 2), heightAt(x, z + d / 2)) - 0.3, ca = Math.cos(a), sa = Math.sin(a);
        const P = (lx, lz) => [x + lx * ca + lz * sa, z - lx * sa + lz * ca];
        const wall = new THREE.BoxGeometry(w, h + 0.3, d).rotateY(a); wall.translate(x, y + (h + 0.3) / 2, z); (barn ? wood : stone).push(colored(wall, barn ? 0x7a3324 : [0xe6dcc6, 0xd8ccb0, 0xf0ead8][Math.floor(rnd2() * 3)]));
        // toit : deux pans inclinés qui débordent un peu
        const rh = d * 0.38, over = 0.4, rg = new THREE.BufferGeometry(), hw = w / 2 + over, hd = d / 2 + over, top = y + h + 0.3 + rh;
        const v = [[-hw, y + h + 0.3 - 0.2, -hd], [hw, y + h + 0.3 - 0.2, -hd], [hw, top, 0], [-hw, top, 0], [-hw, y + h + 0.3 - 0.2, hd], [hw, y + h + 0.3 - 0.2, hd]];
        const pos = []; const tri = (A, B, C) => { for (const V of [A, B, C]) { const [X, Z] = P(V[0], V[2]); pos.push(X, V[1], Z); } };
        tri(v[0], v[1], v[2]); tri(v[0], v[2], v[3]); tri(v[5], v[4], v[3]); tri(v[5], v[3], v[2]);
        rg.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); rg.computeVertexNormals(); roofs.push(colored(rg, barn ? 0x5a5f66 : [0xb4583a, 0xa04a32, 0xc06a48][Math.floor(rnd2() * 3)]));
        // pignons
        const gg = new THREE.BufferGeometry(), gp = [];
        for (const sd of [-1, 1]) for (const V of [[sd * w / 2, y + h + 0.3, -d / 2], [sd * w / 2, y + h + 0.3, d / 2], [sd * w / 2, top - 0.05, 0]]) { const [X, Z] = P(V[0], V[2]); gp.push(X, V[1], Z); }
        gg.setAttribute('position', new THREE.Float32BufferAttribute(gp, 3)); gg.computeVertexNormals(); (barn ? wood : stone).push(colored(gg, barn ? 0x7a3324 : 0xe0d6c0));
        // fenêtres et volets, porte
        if (!barn) { const nWin = Math.max(2, Math.floor(w / 3)); for (let k = 0; k < nWin; k++) for (const sd of [-1, 1]) for (const fl of h > 5 ? [1.6, 4.2] : [1.6]) {
            const lx = -w / 2 + (k + 0.5) * w / nWin, [X, Z] = P(lx, sd * (d / 2 + 0.03)); const win = new THREE.BoxGeometry(0.9, 1.2, 0.08).rotateY(a).translate(X, y + 0.3 + fl, Z); dark.push(colored(win, 0x1a1e24));
            for (const s3 of [-1, 1]) { const [X2, Z2] = P(lx + s3 * 0.72, sd * (d / 2 + 0.05)); white.push(colored(new THREE.BoxGeometry(0.42, 1.3, 0.06).rotateY(a).translate(X2, y + 0.3 + fl, Z2), [0x4a6a8a, 0x5a7a4a, 0x8a5a3a][Math.floor(rnd2() * 3)])); } }
          const [cx2, cz2] = P(w * 0.3, 0); stone.push(colored(new THREE.BoxGeometry(0.7, 2.2, 0.7).translate(cx2, top - 0.2, cz2), 0xc8bca4));   // cheminée
        } else { const [X, Z] = P(0, d / 2 + 0.05); dark.push(colored(new THREE.BoxGeometry(w * 0.4, h * 0.75, 0.1).rotateY(a).translate(X, y + 0.3 + h * 0.375, Z), 0x2a1a12)); }
        // collisions : cercles le long du bâtiment
        const n2 = Math.max(1, Math.round(w / d)); for (let k = 0; k < n2; k++) { const [X, Z] = P(-w / 2 + (k + 0.5) * w / n2, 0); solids.push([X, Z, Math.min(w / n2, d) * 0.62]); }
        placed.push([x, z, Math.hypot(w, d) / 2 + 2]);
      };
      // fermes : un corps de logis, une grange, un hangar, des bottes de foin dans le pré voisin
      for (const f of [0.03, 0.12, 0.2, 0.3, 0.39, 0.5, 0.58, 0.67, 0.76, 0.86, 0.94]) {
        const sp = spotNear(f, 45, 280, 30); if (!sp) continue; const [x, z, a] = sp, ca = Math.cos(a), sa = Math.sin(a); pois.push({ t: 'ferme', x, z, a });
        house(x, z, a, 11 + rnd2() * 4, 7.5, 5.6, false);
        house(x + ca * 18 + sa * 6, z - sa * 18 + ca * 6, a + Math.PI / 2, 16, 10, 6.5, true);
        if (rnd2() < 0.7) house(x - ca * 15 + sa * 10, z + sa * 15 + ca * 10, a, 8, 6.5, 3.6, false);
        for (let k = 0; k < 10 + rnd2() * 10; k++) { const bx = x + (rnd2() - 0.5) * 120, bz = z + (rnd2() - 0.5) * 120; if (!freeAt(bx, bz, 2)) continue;
          const br = new THREE.CylinderGeometry(0.75, 0.75, 1.25, 16).rotateZ(Math.PI / 2).rotateY(rnd2() * 6.28); br.translate(bx, heightAt(bx, bz) + 0.68, bz); bales.push(colored(br, [0xc8a858, 0xb89848, 0xd4b468][Math.floor(rnd2() * 3)]));
          solids.push([bx, bz, 0.8]); placed.push([bx, bz, 1.5]); }
      }
      // ---------- villages : maisons en bord de route (deux rangées), église et clocher, lampadaires, panneaux d'entrée ----------
      const poles = [], lampsG = [], signs = [];
      const roadA = (i) => Math.atan2(-T.tz[i], T.tx[i]);   // orientation d'un bâtiment dont la façade longe la route
      for (const S of sites) if (S.t === 'village') {
        const N = T.N, span = Math.round(165 / T.ds), step = Math.max(1, Math.round(17 / T.ds));
        for (let k = -span; k <= span; k += step) {
          const i = (S.i + k + N) % N, a = roadA(i), core = 1 - Math.abs(k) / span;
          for (const sd of [-1, 1]) for (const row of [0, 1]) {
            if (rnd2() > (row ? 0.25 + 0.5 * core : 0.75 + 0.2 * core)) continue;    // plus serré au centre du village
            const o = sd * (HALF + 12 + row * 21 + rnd2() * 3), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o;
            if (lakeDepth(x, z) > 0 || placed.some(p => Math.hypot(x - p[0], z - p[1]) < p[2] + 5)) continue;
            const w = 8 + rnd2() * 5, dd = 7 + rnd2() * 2, h = rnd2() < 0.35 ? 6.4 : 3.6 + rnd2() * 1.4;
            house(x, z, a, w, dd, h, false); pois.push({ t: 'maison', x, z, a, w, d: dd });
          }
          // lampadaires des deux côtés, un sur deux
          if ((k / step) % 2 === 0) for (const sd of [-1, 1]) { const o = sd * (HALF + 2.6), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, y = heightAt(x, z);
            poles.push(colored(new THREE.CylinderGeometry(0.09, 0.13, 6.2, 6).translate(x, y + 3.1, z), 0x3a3d44));
            const hx = x + T.tz[i] * sd * 0.9, hz = z - T.tx[i] * sd * 0.9;
            poles.push(colored(new THREE.BoxGeometry(0.25, 0.12, 1.2).rotateY(Math.atan2(T.tz[i] * sd, -T.tx[i] * sd)).translate((x + hx) / 2, y + 6.15, (z + hz) / 2), 0x3a3d44));
            lampsG.push(new THREE.SphereGeometry(0.22, 8, 6).scale(1, 0.55, 1).translate(hx, y + 6.0, hz)); solids.push([x, z, 0.25]); }
        }
        // église : nef, clocher carré et flèche d'ardoise, à l'écart de la route au centre du village
        { const sd = rnd2() < 0.5 ? -1 : 1, i = S.i, o = sd * (HALF + 52), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, a = roadA(i), ca = Math.cos(a), sa = Math.sin(a);
          if (lakeDepth(x, z) === 0) { house(x, z, a, 20, 10, 8.5, false); pois.push({ t: 'maison', x, z, a, w: 20, d: 10 });
            const tx2 = x + ca * 12.5, tz2 = z - sa * 12.5, y = heightAt(tx2, tz2) - 0.3;
            stone.push(colored(new THREE.BoxGeometry(5.2, 22, 5.2).rotateY(a).translate(tx2, y + 11, tz2), 0xddd2bc));
            roofs.push(colored(new THREE.ConeGeometry(4.1, 11, 4).rotateY(a + Math.PI / 4).translate(tx2, y + 27.5, tz2), 0x4a5058));
            dark.push(colored(new THREE.CylinderGeometry(1.1, 1.1, 0.2, 16).rotateX(Math.PI / 2).rotateY(a).translate(tx2 - sa * 2.65, y + 17, tz2 - ca * 2.65), 0xf0e6c8));   // horloge
            solids.push([tx2, tz2, 3.4]); pois.push({ t: 'eglise', x: tx2, z: tz2, a }); } }
        // panneaux d'entrée et de sortie : nom du village, cadre rouge
        const tex = canvasTex(256, 96, (g) => { g.fillStyle = '#f4f1e8'; g.fillRect(0, 0, 256, 96); g.strokeStyle = '#c8161e'; g.lineWidth = 10; g.strokeRect(7, 7, 242, 82);
          g.fillStyle = '#111'; g.font = `700 ${S.nom.length > 14 ? 26 : 34}px "Chakra Petch", sans-serif`; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(S.nom.toUpperCase(), 128, 50); });
        disposables.push(tex);
        for (const k of [-span - 8, span + 8]) { const i = (S.i + k + N) % N, sd = k < 0 ? 1 : -1, o = sd * (HALF + 3.4), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, y = heightAt(x, z);
          const m = add(new THREE.PlaneGeometry(2.6, 1, 1, 1), new THREE.MeshStandardMaterial({ map: tex, roughness: 0.6, side: THREE.DoubleSide })); m.position.set(x, y + 2.2, z); m.rotation.y = T.heading(i) + (k < 0 ? 0 : Math.PI);
          poles.push(colored(new THREE.CylinderGeometry(0.06, 0.06, 2.4, 6).translate(x, y + 1.2, z), 0x777a80)); }
        pois.push({ t: 'village', x: S.x, z: S.z, nom: S.nom });
      }
      // ---------- Néon City : immeubles de part et d'autre de la route, façades vitrées aux fenêtres éclairées, enseignes au néon, trottoirs ----------
      if (REG) { const rg = def.regions.find(r => r.id === 'ville'), N = T.N, i0 = Math.floor(rg.f0 * N), i1 = Math.floor(rg.f1 * N), len = ((i1 - i0) % N + N) % N;
        const night = !!(th.nuit || th.phares);
        const pals = [['#ffd9a0', '#ffffff', '#a0d8ff'], ['#ff7ad8', '#7af0ff', '#ffe27a'], ['#fff2c8', '#c8e6ff', '#ffc8a0']];
        const facs = pals.map((pl, k) => facadeTex(pl, night ? 0.55 : 0.25, ['#7d8088', '#5a5e68', '#9a948a'][k])); for (const f of facs) disposables.push(f.alb, f.emis, f.rm);
        const geos = facs.map(() => []), neonG = [[], [], []], walk = [];
        const boxUV = (w, h, dd) => { const g = new THREE.BoxGeometry(w, h, dd), uv = g.attributes.uv;
          // faces : +x, -x, +y, -y, +z, -z (4 sommets chacune) ; texture = 16 colonnes de 1,5 m x 32 étages de 3,5 m
          for (let f = 0; f < 6; f++) for (let v = 0; v < 4; v++) { const k = f * 4 + v, wd = f < 2 ? dd : w; if (f === 2 || f === 3) uv.setXY(k, 0.99, 0.99); else uv.setXY(k, uv.getX(k) * wd / 24, uv.getY(k) * h / 112); }
          return g; };
        const ncol = [[1, 0.17, 0.82], [0.1, 0.9, 1], [1, 0.82, 0.25]];
        for (let k = 0; k < len; k += Math.max(1, Math.round(26 / T.ds))) { const i = (i0 + k) % N, edge = Math.min(k, len - k) / len, a = Math.atan2(-T.tz[i], T.tx[i]);
          for (const sd of [-1, 1]) for (let row = 0; row < 3; row++) {
            if (rnd2() < 0.12 + row * 0.15) continue;
            const w = 16 + rnd2() * 14, dd = 14 + rnd2() * 10, core = Math.min(1, edge * 5), h = (10 + rnd2() * 24 + core * rnd2() * 70) * (row === 0 ? 1 : 1.3);
            const o = sd * (HALF + 12 + dd / 2 + row * 34), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o;
            if (lakeDepth(x, z) > 0 || placed.some(p => Math.hypot(x - p[0], z - p[1]) < p[2] + 6)) continue;
            const y = heightAt(x, z) - 0.5, fi = Math.floor(rnd2() * 3);
            geos[fi].push(boxUV(w, h, dd).rotateY(a).translate(x, y + h / 2, z));
            if (rnd2() < 0.55) { const ci = Math.floor(rnd2() * 3); neonG[ci].push(new THREE.BoxGeometry(w + 0.3, 0.45, dd + 0.3).rotateY(a).translate(x, y + h - 1.2, z)); }   // bandeau lumineux au sommet
            if (row === 0 && rnd2() < 0.4) { const ci = Math.floor(rnd2() * 3), [px, pz] = [x + T.tz[i] * sd * (dd / 2 + 0.3), z - T.tx[i] * sd * (dd / 2 + 0.3)];
              neonG[ci].push(new THREE.BoxGeometry(0.4, 6 + rnd2() * 6, 2.2).rotateY(a + Math.PI / 2).translate(px, y + 12 + rnd2() * 10, pz)); }   // enseigne verticale
            const n2 = Math.max(1, Math.round(w / dd)); for (let m = 0; m < n2; m++) { const lx = -w / 2 + (m + 0.5) * w / n2; solids.push([x + Math.cos(a) * lx, z - Math.sin(a) * lx, Math.min(w / n2, dd) * 0.62]); }
            placed.push([x, z, Math.hypot(w, dd) / 2]); pois.push({ t: 'immeuble', x, z, a, w, d: dd });
          }
          if ((k / Math.max(1, Math.round(26 / T.ds))) % 2 === 0) for (const sd of [-1, 1]) { const o = sd * (HALF + 2.6), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, y = heightAt(x, z);
            poles.push(colored(new THREE.CylinderGeometry(0.1, 0.14, 8, 6).translate(x, y + 4, z), 0x2a2c33)); lampsG.push(new THREE.SphereGeometry(0.3, 8, 6).scale(1, 0.5, 1).translate(x - T.tz[i] * sd * 1.2, y + 7.9, z + T.tx[i] * sd * 1.2)); solids.push([x, z, 0.25]); }
        }
        // trottoirs le long de la ville
        for (const sd of [-1, 1]) { const pos = [], idx = []; let c = 0;
          for (let k = 0; k <= len; k += 2) { const i = (i0 + k) % N; for (const o of [HALF + 0.6, HALF + 9]) { const oo = sd * o, x = T.px[i] - T.tz[i] * oo, z = T.pz[i] + T.tx[i] * oo; pos.push(x, heightAt(x, z) + 0.12, z); }
            if (k > 0) idx.push(c - 2, c - 1, c, c - 1, c + 1, c); c += 2; }
          const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setIndex(idx); g.computeVertexNormals(); walk.push(g); }
        const wm = add(mergeGeometries(walk), new THREE.MeshStandardMaterial({ color: 0x5c5d62, roughness: 0.85, side: THREE.DoubleSide, polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -2 })); wm.renderOrder = 2;
        facs.forEach((f, k) => { if (geos[k].length) add(mergeGeometries(geos[k]), new THREE.MeshStandardMaterial({ map: f.alb, roughness: 1, metalness: 1, roughnessMap: f.rm, metalnessMap: f.rm, emissive: 0xffffff, emissiveMap: f.emis, emissiveIntensity: night ? 1.4 : 0.35, envMapIntensity: 1.1 })); });
        neonG.forEach((gs, k) => { if (gs.length) add(mergeGeometries(gs), new THREE.MeshBasicMaterial({ color: new THREE.Color().fromArray(ncol[k]).multiplyScalar(night ? 3 : 1.6) })); });
        const ci = (i0 + Math.floor(len / 2)) % N; pois.push({ t: 'ville', x: T.px[ci], z: T.pz[ci], nom: rg.nom });
      }
      // ---------- la vie : passants, vaches et moutons, oiseaux (animés par la carte graphique) ----------
      {
        // modèle fait de pavés : chaque sommet sait à quelle partie il appartient (jambe, bras, tête qui broute) et autour de quel point elle pivote
        const build = (parts) => { const pos = [], nor = [], part = [], slot = [], piv = [];
          for (const [w, h, d, x, y, z, pt, sl, py, pz] of parts) { const g = new THREE.BoxGeometry(w, h, d).toNonIndexed(); g.translate(x, y, z); const P = g.attributes.position, Nn = g.attributes.normal;
            for (let i = 0; i < P.count; i++) { pos.push(P.getX(i), P.getY(i), P.getZ(i)); nor.push(Nn.getX(i), Nn.getY(i), Nn.getZ(i)); part.push(pt); slot.push(sl); piv.push(py ?? 0, pz ?? 0); } }
          const g = new THREE.InstancedBufferGeometry(); g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3));
          g.setAttribute('aPart', new THREE.Float32BufferAttribute(part, 1)); g.setAttribute('aSlot', new THREE.Float32BufferAttribute(slot, 1)); g.setAttribute('aPiv', new THREE.Float32BufferAttribute(piv, 2)); return g; };
        // humain : jambes (1, 2), bras (3, 4), tronc, tête, cheveux ; emplacements de couleur : 0 peau, 1 haut, 2 bas, 3 cheveux, 4 chaussures
        const human = build([[0.16, 0.8, 0.18, -0.11, 0.46, 0, 1, 2, 0.88, 0], [0.16, 0.8, 0.18, 0.11, 0.46, 0, 2, 2, 0.88, 0], [0.17, 0.08, 0.26, -0.11, 0.04, 0.04, 1, 4, 0.88, 0], [0.17, 0.08, 0.26, 0.11, 0.04, 0.04, 2, 4, 0.88, 0],
          [0.42, 0.6, 0.24, 0, 1.17, 0, 0, 1], [0.11, 0.6, 0.13, -0.28, 1.15, 0, 3, 1, 1.42, 0], [0.11, 0.6, 0.13, 0.28, 1.15, 0, 4, 1, 1.42, 0], [0.09, 0.1, 0.1, -0.28, 0.82, 0, 3, 0, 1.42, 0], [0.09, 0.1, 0.1, 0.28, 0.82, 0, 4, 0, 1.42, 0],
          [0.1, 0.1, 0.1, 0, 1.51, 0, 0, 0], [0.24, 0.26, 0.24, 0, 1.68, 0, 0, 0], [0.26, 0.1, 0.26, 0, 1.83, -0.01, 0, 3]]);
        // vache et mouton : corps, pattes, tête qui s'abaisse pour brouter (partie 5, pivot au cou)
        const cow = build([[0.7, 0.62, 1.6, 0, 1.05, 0, 0, 1], [0.15, 0.75, 0.15, -0.24, 0.38, 0.6, 1, 2, 0.75, 0.6], [0.15, 0.75, 0.15, 0.24, 0.38, 0.6, 2, 2, 0.75, 0.6], [0.15, 0.75, 0.15, -0.24, 0.38, -0.6, 2, 2, 0.75, -0.6], [0.15, 0.75, 0.15, 0.24, 0.38, -0.6, 1, 2, 0.75, -0.6],
          [0.36, 0.36, 0.5, 0, 1.25, 1.0, 5, 1, 1.25, 0.78], [0.3, 0.2, 0.14, 0, 1.14, 1.28, 5, 4, 1.25, 0.78], [0.5, 0.06, 0.06, 0, 1.45, 0.92, 5, 4, 1.25, 0.78]]);
        const sheep = build([[0.62, 0.55, 0.9, 0, 0.72, 0, 0, 1], [0.1, 0.45, 0.1, -0.18, 0.23, 0.32, 1, 2, 0.45, 0.32], [0.1, 0.45, 0.1, 0.18, 0.23, 0.32, 2, 2, 0.45, 0.32], [0.1, 0.45, 0.1, -0.18, 0.23, -0.32, 2, 2, 0.45, -0.32], [0.1, 0.45, 0.1, 0.18, 0.23, -0.32, 1, 2, 0.45, -0.32],
          [0.24, 0.26, 0.32, 0, 0.82, 0.55, 5, 4, 0.82, 0.42]]);
        const lifeMat = new THREE.ShaderMaterial({ uniforms: Object.assign(gUni(), { anim: { value: 0 } }),
          vertexShader: `attribute float aPart; attribute float aSlot; attribute vec2 aPiv; attribute vec3 aPos; attribute vec2 aDir; attribute vec4 aWalk; attribute vec3 aC1; attribute vec3 aC2;
            uniform float time; varying vec3 vCol; varying vec3 vN; varying vec3 vW;
            float hs(float n){ return fract(sin(n*91.3)*43758.5); }
            void main(){ float L = aWalk.x, sp = aWalk.y, ph = aWalk.z, sc = aWalk.w, walk = L > 0.01 ? 1.0 : 0.0;
              float s = walk > 0.5 ? mod(time*sp + ph*L, 2.0*L) : 0.0, fw = s < L ? 1.0 : -1.0, dd = s < L ? s : 2.0*L - s;
              vec2 f = aDir * fw; float t = time*sp*(sc > 1.3 ? 1.6 : 2.7) + ph*7.0;
              vec3 p = position, n = normal; float ang = 0.0;
              if (aPart > 0.5 && aPart < 1.5) ang = sin(t)*0.55*walk; else if (aPart > 1.5 && aPart < 2.5) ang = -sin(t)*0.55*walk;
              else if (aPart > 2.5 && aPart < 3.5) ang = -sin(t)*0.45*walk; else if (aPart > 3.5 && aPart < 4.5) ang = sin(t)*0.45*walk;
              else if (aPart > 4.5) ang = 0.15 + 0.55*smoothstep(0.2, 0.8, 0.5 + 0.5*sin(time*0.45 + ph*11.0));   // la tête descend vers l'herbe
              if (ang != 0.0) { float c = cos(ang), sn = sin(ang); p.yz -= aPiv; p = vec3(p.x, p.y*c - p.z*sn, p.y*sn + p.z*c); p.yz += aPiv; n = vec3(n.x, n.y*c - n.z*sn, n.y*sn + n.z*c); }
              p *= sc; p.y += abs(sin(t))*0.035*walk*sc;
              vec3 wp = vec3(p.x*f.y + p.z*f.x, p.y, -p.x*f.x + p.z*f.y);
              vW = aPos + vec3(aDir.x, 0.0, aDir.y)*dd + wp; vN = normalize(vec3(n.x*f.y + n.z*f.x, n.y, -n.x*f.x + n.z*f.y));
              float k = hs(ph*13.0); vec3 skin = mix(vec3(0.96, 0.78, 0.64), vec3(0.42, 0.27, 0.18), k*k);
              vec3 hair = mix(vec3(0.08, 0.06, 0.05), vec3(0.75, 0.6, 0.35), step(0.78, hs(ph*7.0)));
              vCol = aSlot < 0.5 ? skin : aSlot < 1.5 ? aC1 : aSlot < 2.5 ? aC2 : aSlot < 3.5 ? hair : vec3(0.08);
              gl_Position = projectionMatrix * viewMatrix * vec4(vW, 1.0); }`,
          fragmentShader: SH_GLSL + `uniform vec3 sunDir; uniform vec3 sunCol; uniform vec3 amb; uniform vec3 fogColor; uniform float fogDensity; varying vec3 vCol; varying vec3 vN; varying vec3 vW;
            void main(){ vec3 N = normalize(vN); float dist = length(cameraPosition - vW);
              vec3 col = vCol * (amb*(0.55 + 0.25*N.y) + sunCol * max(dot(N, sunDir)*0.8 + 0.2, 0.0) * 1.2 * ombreSoleil(vW, N));
              col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist)); gl_FragColor = vec4(col, 1.0);
              #include <tonemapping_fragment>
              #include <colorspace_fragment>
            }` });
        timed.push(lifeMat); disposables.push(lifeMat, human, cow, sheep);
        // un groupe d'instances par lieu (village, ville, festival, ferme) : écarté quand il est loin ou hors champ
        const herd = (base, list, cx2, cz2, rad) => { if (!list.length) return; const g = new THREE.InstancedBufferGeometry(); g.index = base.index;
          for (const k of ['position', 'normal', 'aPart', 'aSlot', 'aPiv']) g.setAttribute(k, base.attributes[k]);
          const A = (n, sz) => new Float32Array(list.length * sz), P = A(0, 3), D = A(0, 2), Wk = A(0, 4), C1 = A(0, 3), C2 = A(0, 3);
          list.forEach((o, i) => { P.set(o.p, i * 3); D.set(o.d, i * 2); Wk.set(o.w, i * 4); C1.set(o.c1, i * 3); C2.set(o.c2, i * 3); });
          g.setAttribute('aPos', new THREE.InstancedBufferAttribute(P, 3)); g.setAttribute('aDir', new THREE.InstancedBufferAttribute(D, 2)); g.setAttribute('aWalk', new THREE.InstancedBufferAttribute(Wk, 4));
          g.setAttribute('aC1', new THREE.InstancedBufferAttribute(C1, 3)); g.setAttribute('aC2', new THREE.InstancedBufferAttribute(C2, 3)); g.instanceCount = list.length;
          g.boundingSphere = new THREE.Sphere(new THREE.Vector3(cx2, heightAt(cx2, cz2), cz2), rad); disposables.push(g);
          const m = new THREE.Mesh(g, lifeMat); m.boundingSphere = g.boundingSphere; group.add(m); lifeCull.push(m); };
        const lifeCull = [], lifeD = q.lite ? 500 : 900;
        updaters.push((cam) => { for (const m of lifeCull) { const c = m.boundingSphere.center; m.visible = Math.hypot(c.x - cam.position.x, c.z - cam.position.z) - m.boundingSphere.radius < lifeD; } });
        const shirts = [[0.85, 0.2, 0.2], [0.15, 0.35, 0.75], [0.95, 0.95, 0.92], [0.2, 0.55, 0.3], [0.95, 0.75, 0.15], [0.55, 0.25, 0.65], [0.12, 0.12, 0.14], [0.9, 0.45, 0.6], [0.3, 0.7, 0.85]];
        const pants = [[0.12, 0.18, 0.35], [0.2, 0.2, 0.22], [0.45, 0.38, 0.28], [0.08, 0.08, 0.1], [0.6, 0.6, 0.62]];
        const pk = (a) => a[Math.floor(rnd2() * a.length)];
        const walker = (x, z, dx, dz, len, speedK = 1) => ({ p: [x, heightAt(x, z), z], d: [dx, dz], w: [len, (1.0 + rnd2() * 0.6) * speedK, rnd2(), 0.9 + rnd2() * 0.2], c1: pk(shirts), c2: pk(pants) });
        const along = (i0, span, n, latMin, latMax) => { const out = []; for (let k = 0; k < n; k++) { const i = ((i0 + Math.floor((rnd2() * 2 - 1) * span)) % T.N + T.N) % T.N, sd = rnd2() < 0.5 ? -1 : 1, o = sd * (HALF + latMin + rnd2() * (latMax - latMin));
          const x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, dir = rnd2() < 0.5 ? 1 : -1; if (lakeDepth(x, z) > 0) continue;
          out.push(rnd2() < 0.12 ? Object.assign(walker(x, z, T.tx[i] * dir, T.tz[i] * dir, 0), { w: [0, 0, rnd2(), 0.9 + rnd2() * 0.2] }) : walker(x, z, T.tx[i] * dir, T.tz[i] * dir, 12 + rnd2() * 40)); } return out; };   // quelques-uns attendent, immobiles
        const nk = q.lite ? 0.55 : 1;
        for (const S of sites) {
          if (S.t === 'village') herd(human, along(S.i, Math.round(150 / T.ds), Math.round(45 * nk), 3.6, 6.4), S.x, S.z, 230);
          if (S.t === 'festival') { const L2 = []; for (let k = 0; k < Math.round(170 * nk); k++) { const a = rnd2() * 6.283, r = 15 + Math.sqrt(rnd2()) * 85, x = S.x + Math.cos(a) * r, z = S.z + Math.sin(a) * r, h = rnd2() * 6.283;
              L2.push(walker(x, z, Math.cos(h), Math.sin(h), 8 + rnd2() * 30, 0.8)); } herd(human, L2, S.x, S.z, 140); }
        }
        if (REG) { const rg = def.regions.find(r => r.id === 'ville'), i0 = Math.floor(rg.f0 * T.N), len = ((Math.floor(rg.f1 * T.N) - i0) % T.N + T.N) % T.N, seg = Math.round(800 / T.ds);
          for (let k = 0; k < len; k += seg) { const ic = (i0 + k + seg / 2) % T.N | 0; herd(human, along(ic, seg / 2, Math.round(120 * nk), 3.2, 8.6), T.px[ic], T.pz[ic], 520); } }
        // troupeaux près des fermes
        for (const f of pois) if (f.t === 'ferme') { const cows = [], sheeps = [], isSheep = rnd2() < 0.4, n = 12 + Math.floor(rnd2() * 10);
          const ang = rnd2() * 6.283, fx = f.x + Math.cos(ang) * 50, fz = f.z + Math.sin(ang) * 50;
          for (let k = 0; k < n; k++) { const x = fx + (rnd2() - 0.5) * 50, z = fz + (rnd2() - 0.5) * 50; if (lakeDepth(x, z) > 0 || distTrack(x, z) < HALF + 10) continue; const h = rnd2() * 6.283, moving = rnd2() < 0.3;
            const o = { p: [x, heightAt(x, z), z], d: [Math.cos(h), Math.sin(h)], w: [moving ? 3 + rnd2() * 5 : 0, 0.35, rnd2(), isSheep ? 1 : 1.35], c1: isSheep ? [0.92, 0.9, 0.84] : pk([[0.95, 0.94, 0.9], [0.45, 0.28, 0.16], [0.12, 0.1, 0.1], [0.75, 0.55, 0.35]]), c2: isSheep ? [0.15, 0.13, 0.12] : [0.3, 0.25, 0.2] };
            (isSheep ? sheeps : cows).push(o); }
          herd(cow, cows, fx, fz, 60); herd(sheep, sheeps, fx, fz, 60); }
        // oiseaux : vols qui tournent en rond au-dessus des prés, mouettes blanches sur la côte
        { const bp = [-0.9, 0, -0.1, 0, 0, 0.25, 0, 0, -0.35, 0.9, 0, -0.1, 0, 0, 0.25, 0, 0, -0.35], bw = [1, 0, 0, 1, 0, 0];
          const bg = new THREE.InstancedBufferGeometry(); bg.setAttribute('position', new THREE.Float32BufferAttribute(bp, 3)); bg.setAttribute('aWing', new THREE.Float32BufferAttribute(bw, 1));
          const C = [], O = []; const nf = q.lite ? 26 : 50;
          for (let k = 0; k < nf; k++) { const i = Math.floor(rnd2() * T.N), o = (rnd2() * 2 - 1) * (120 + rnd2() * 600), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, gull = REG ? REG.at(x, z).cote > 0.5 : false;
            const y = heightAt(x, z) + 35 + rnd2() * 50, r = 25 + rnd2() * 50, w = (rnd2() < 0.5 ? -1 : 1) * (0.25 + rnd2() * 0.2);
            for (let b = 0; b < 9; b++) { C.push(x + (rnd2() - 0.5) * 20, y + (rnd2() - 0.5) * 8, z + (rnd2() - 0.5) * 20, gull ? 1 : 0); O.push(r * (0.7 + rnd2() * 0.5), w, rnd2() * 6.283, 0.8 + rnd2() * 0.5); } }
          bg.setAttribute('aC', new THREE.InstancedBufferAttribute(new Float32Array(C), 4)); bg.setAttribute('aO', new THREE.InstancedBufferAttribute(new Float32Array(O), 4)); bg.instanceCount = C.length / 4;
          const bm = new THREE.ShaderMaterial({ side: THREE.DoubleSide, uniforms: { time: { value: 0 }, fogColor: { value: FOG }, fogDensity: { value: th.dens }, sunCol: { value: sunC } },
            vertexShader: `attribute float aWing; attribute vec4 aC; attribute vec4 aO; uniform float time; varying float vG; varying float vD;
              void main(){ float a = time*aO.y + aO.z; vec3 c = aC.xyz + vec3(cos(a), 0.0, sin(a))*aO.x; c.y += sin(time*0.7 + aO.z*3.0)*3.0;
                vec2 f = normalize(vec2(-sin(a), cos(a)) * sign(aO.y)); vec3 p = position * aO.w; p.y += aWing * sin(time*9.0 + aO.z*5.0) * 0.45 * aO.w;
                vec3 wp = c + vec3(p.x*f.y + p.z*f.x, p.y, -p.x*f.x + p.z*f.y); vG = aC.w; vD = length(cameraPosition - wp);
                gl_Position = projectionMatrix * viewMatrix * vec4(wp, 1.0); }`,
            fragmentShader: `uniform vec3 fogColor; uniform float fogDensity; uniform vec3 sunCol; varying float vG; varying float vD;
              void main(){ vec3 col = vG > 0.5 ? vec3(0.95)*0.5*(0.6 + 0.4*sunCol) : vec3(0.06, 0.06, 0.07); col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*vD*vD)); gl_FragColor = vec4(col, 1.0);
                #include <tonemapping_fragment>
                #include <colorspace_fragment>
              }` });
          const birds = new THREE.Mesh(bg, bm); birds.frustumCulled = false; group.add(birds); timed.push(bm); disposables.push(bg, bm); }
      }
      if (poles.length) add(mergeGeometries(poles), new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.5, metalness: 0.6 }));
      if (lampsG.length) add(mergeGeometries(lampsG), new THREE.MeshBasicMaterial({ color: new THREE.Color(1.0, 0.8, 0.5).multiplyScalar(th.nuit || th.phares ? 4 : 1.2) }));
      const mk = (arr, m) => { if (arr.length) { const me = add(mergeGeometries(arr), m); me.castShadow = false; } };
      mk(stone, noisy(new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.92, metalness: 0 }), 2.5, 0.35));
      mk(wood, noisy(new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.85, metalness: 0 }), 6, 0.4));
      mk(roofs, noisy(new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.8, metalness: 0, side: THREE.DoubleSide }), 9, 0.45));
      mk(bales, noisy(new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 1, metalness: 0 }), 14, 0.5));
      mk(dark, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.15, metalness: 0.6 }));
      mk(white, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.7, metalness: 0 }));
      // éoliennes sur les hauteurs : mât de 70 m, nacelle, trois pales qui tournent lentement
      const towers = [], rotors = [], white2 = new THREE.MeshStandardMaterial({ color: 0xf2f4f6, roughness: 0.5, metalness: 0.1 });
      const bladeGeo = (() => { const gs = []; for (let k = 0; k < 3; k++) { const b2 = new THREE.BoxGeometry(1.6, 26, 0.35); b2.translate(0.3, 13.5, 0); const p2 = b2.attributes.position; for (let i = 0; i < p2.count; i++) { if (p2.getY(i) > 13.5) p2.setX(i, p2.getX(i) * 0.35); } b2.rotateZ(k * Math.PI * 2 / 3); gs.push(b2); }
        gs.push(new THREE.SphereGeometry(1.4, 12, 8).scale(1, 1, 1.6)); return mergeGeometries(gs.map(g => g.toNonIndexed())); })();
      disposables.push(bladeGeo, white2);
      for (const f of [0.05, 0.15, 0.26, 0.35, 0.47, 0.56, 0.66, 0.74, 0.85, 0.95]) {
        const sp = spotNear(f, 380, 760, 12); if (!sp) continue; const [x, z] = sp, y = heightAt(x, z) - 1; pois.push({ t: 'eolienne', x, z });
        towers.push(new THREE.CylinderGeometry(1.0, 1.9, 72, 14).translate(x, y + 36, z), new THREE.BoxGeometry(2.6, 3, 7).translate(x, y + 73, z + 0.5));
        const rot = new THREE.Mesh(bladeGeo, white2); rot.position.set(x, y + 73, z - 3.4); rot.rotation.z = rnd2() * 6; group.add(rot); rotors.push([rot, 0.55 + rnd2() * 0.3]);
        solids.push([x, z, 2.2]); placed.push([x, z, 14]);
      }
      if (towers.length) add(mergeGeometries(towers.map(g => g.toNonIndexed())), white2);
      updaters.push((cam, dt) => { for (const [r2, sp] of rotors) r2.rotation.z -= sp * dt; });
      // ---------- Festival Néon : esplanade, arche d'entrée, grande scène et écran géant, projecteurs, grande roue, chapiteaux, foule, podiums ----------
      for (const S of sites) if (S.t !== 'festival') continue; else {
        const ux = S.ux, uz = S.uz, vx = -uz, vz = ux, L = (lu, lv) => [S.x + ux * lu + vx * lv, S.z + uz * lu + vz * lv];
        const fa = Math.atan2(ux, uz);   // rotation Y qui aligne l'axe local +z sur la direction route → festival
        const box = (arr, w, h, d, lu, lv, y, col, rot = 0) => { const [x, z] = L(lu, lv); arr.push(colored(new THREE.BoxGeometry(w, h, d).rotateY(fa + rot).translate(x, y, z), col)); return [x, z]; };
        const metal = [], paint = [], neonA = [], neonB = [], neonC = [], tentG = [];
        // esplanade en enrobé sombre et allée d'accès depuis la route
        { const g = new THREE.CircleGeometry(112, 72).rotateX(-Math.PI / 2); const m = add(g, new THREE.MeshStandardMaterial({ color: 0x2b2c31, roughness: 0.82, metalness: 0, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -4 })); m.position.set(S.x, 0.04, S.z); m.renderOrder = 2;
          const a2 = add(new THREE.PlaneGeometry(16, 60).rotateX(-Math.PI / 2), m.material); const [ax, az] = L(-128, 0); a2.position.set(ax, 0.04, az); a2.rotation.y = fa; a2.renderOrder = 2;
          // marquage lumineux au sol : anneau et allée
          const ring = add(new THREE.RingGeometry(104, 106, 96).rotateX(-Math.PI / 2), new THREE.MeshBasicMaterial({ color: new THREE.Color(0.1, 0.9, 1).multiplyScalar(2.2), polygonOffset: true, polygonOffsetFactor: -3, polygonOffsetUnits: -6 })); ring.position.set(S.x, 0.06, S.z); }
        // arche d'entrée
        { for (const lv of [-11, 11]) { box(metal, 2.2, 15, 2.2, -112, lv, 7.5, 0x1c1d24); box(neonA, 0.3, 14, 0.3, -113.2, lv, 7.5, 0xffffff); }
          box(metal, 24.4, 3.6, 2.4, -112, 0, 15.6, 0x1c1d24); box(neonB, 24.4, 0.3, 0.3, -113.3, 0, 13.7, 0xffffff); box(neonA, 24.4, 0.3, 0.3, -113.3, 0, 17.5, 0xffffff);
          const tex = canvasTex(512, 80, (g) => { g.fillStyle = '#07080d'; g.fillRect(0, 0, 512, 80); const gr = g.createLinearGradient(0, 0, 512, 0); gr.addColorStop(0, '#ff2bd0'); gr.addColorStop(1, '#19e6ff');
            g.fillStyle = gr; g.font = 'italic 700 54px "Chakra Petch", sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.shadowColor = '#ff2bd0'; g.shadowBlur = 16; g.fillText('FESTIVAL NÉON', 256, 42); }); disposables.push(tex);
          for (const sg of [-1, 1]) { const m = add(new THREE.PlaneGeometry(22, 3.3), new THREE.MeshBasicMaterial({ map: tex, color: new THREE.Color(2, 2, 2) })); const [x, z] = L(-112 + sg * 1.25, 0); m.position.set(x, 15.6, z); m.rotation.y = fa + (sg < 0 ? Math.PI : 0); }
          for (const lv of [-11, 11]) { const [x, z] = L(-112, lv); solids.push([x, z, 1.5]); } }
        // grande scène : plateau, mur arrière, toit sur quatre piliers, écran géant animé, enceintes
        { box(metal, 40, 2.4, 18, 72, 0, 1.2, 0x15161c); box(paint, 40.4, 0.4, 18.4, 72, 0, 2.5, 0x2a2b33);
          box(metal, 42, 20, 1.2, 81, 0, 10, 0x0d0e13);
          for (const [lu, lv] of [[63.5, -20], [63.5, 20], [80.5, -20], [80.5, 20]]) { box(metal, 1.1, 21, 1.1, lu, lv, 10.5, 0x2c2e36); const [x, z] = L(lu, lv); solids.push([x, z, 1]); }
          box(metal, 44, 1.4, 20, 72, 0, 21.4, 0x1a1b22); box(neonC, 44, 0.25, 0.25, 62, 0, 20.6, 0xffffff); box(neonA, 0.25, 0.25, 20, 72, -22, 20.6, 0xffffff); box(neonA, 0.25, 0.25, 20, 72, 22, 20.6, 0xffffff);
          for (const lv of [-26, -23, 23, 26]) for (const y of [2.5, 7.5]) box(metal, 2.8, 5, 2.8, 70, lv, y, 0x0b0b0e);
          for (const lv of [-24.5, 24.5]) { const [x, z] = L(70, lv); solids.push([x, z, 3.2]); }
          for (let k = -2; k <= 2; k++) { const [x, z] = L(72, k * 8); solids.push([x, z, 5]); }
          const scr = new THREE.ShaderMaterial({ uniforms: { time: { value: 0 } }, fog: false,
            vertexShader: 'varying vec2 vU; void main(){ vU = uv; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
            fragmentShader: `uniform float time; varying vec2 vU;
              void main(){ vec2 p = vU*vec2(32.0, 12.0); vec2 cell = floor(p), f = fract(p);
                float t = time*0.8, beat = pow(0.5 + 0.5*sin(time*7.85), 6.0);
                float bars = step(vU.y, 0.25 + 0.6*abs(sin(cell.x*0.7 + t*3.0)*sin(cell.x*0.23 - t*1.7)) * (0.6 + 0.4*beat));
                float ring = smoothstep(0.08, 0.0, abs(length((vU - 0.5)*vec2(2.6, 1.0)) - fract(t*0.6)*0.9));
                vec3 a = vec3(1.0, 0.17, 0.82), b = vec3(0.1, 0.9, 1.0), c = mix(a, b, 0.5 + 0.5*sin(cell.x*0.3 + t));
                vec3 col = c * bars * 1.3 + mix(b, a, vU.y) * ring * 1.6 + vec3(0.02, 0.0, 0.05);
                col *= smoothstep(0.5, 0.35, abs(f.x - 0.5)) * smoothstep(0.5, 0.35, abs(f.y - 0.5)) * 0.8 + 0.2;   // pixels de l'écran
                gl_FragColor = vec4(col * (1.6 + beat), 1.0);
                #include <tonemapping_fragment>
                #include <colorspace_fragment>
              }` });
          const sm = add(new THREE.PlaneGeometry(32, 12), scr); const [x, z] = L(80.3, 0); sm.position.set(x, 11.5, z); sm.rotation.y = fa + Math.PI; timed.push(scr); }
        // projecteurs : huit faisceaux colorés qui balaient le ciel au-dessus de la scène
        { const beamGeo = new THREE.CylinderGeometry(0.15, 3.6, 90, 16, 1, true).translate(0, 45, 0);
          const cols = [[1, 0.17, 0.82], [0.1, 0.9, 1], [1, 0.82, 0.25], [0.6, 0.3, 1]];
          const beams = [];
          for (let k = 0; k < 8; k++) { const lv = -21 + k * 6, [x, z] = L(65, lv);
            const m = add(beamGeo, new THREE.ShaderMaterial({ transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide, fog: false, uniforms: { col: { value: new THREE.Color().fromArray(cols[k % 4]) }, k: { value: th.nuit || th.phares ? 0.5 : 0.12 } },
              vertexShader: 'varying float vY; void main(){ vY = position.y / 90.0; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
              fragmentShader: 'uniform vec3 col; uniform float k; varying float vY; void main(){ float a = (1.0 - vY) * (1.0 - vY) * k; gl_FragColor = vec4(col * a, a); }' }), true);
            m.position.set(x, 21.5, z); beams.push([m, k]); }
          updaters.push((cam, dt, time) => { for (const [m, k] of beams) { m.rotation.x = Math.sin(time * 0.7 + k * 0.8) * 0.55; m.rotation.z = Math.cos(time * 0.53 + k * 1.3) * 0.45; } }); }
        // grande roue : deux jantes, rayons, nacelles qui restent à l'horizontale, guirlande lumineuse, pieds en A
        { const R0 = 23, [wx, wz] = L(5, 72), hub = R0 + 4;
          const wheel = new THREE.Group(); wheel.position.set(wx, hub, wz); wheel.rotation.y = fa; group.add(wheel);
          const rimM = new THREE.MeshStandardMaterial({ color: 0xe8ecf2, metalness: 0.7, roughness: 0.3 }); disposables.push(rimM);
          const parts = [];
          for (const zo of [-1.6, 1.6]) parts.push(new THREE.TorusGeometry(R0, 0.32, 8, 96).translate(0, 0, zo));
          for (let k = 0; k < 18; k++) { const a = k / 18 * Math.PI * 2; for (const zo of [-1.6, 1.6]) parts.push(new THREE.CylinderGeometry(0.1, 0.1, R0, 5).translate(0, R0 / 2, 0).rotateZ(a).translate(0, 0, zo)); }
          parts.push(new THREE.CylinderGeometry(1.1, 1.1, 4.4, 16).rotateX(Math.PI / 2));
          const rim = new THREE.Mesh(mergeGeometries(parts.map(g => g.toNonIndexed())), rimM); wheel.add(rim); disposables.push(rim.geometry);
          const bulbs = []; for (let k = 0; k < 72; k++) { const a = k / 72 * Math.PI * 2; bulbs.push(new THREE.SphereGeometry(0.28, 6, 4).translate(Math.cos(a) * R0, Math.sin(a) * R0, 1.95)); }
          const bulbM = new THREE.Mesh(mergeGeometries(bulbs), new THREE.MeshBasicMaterial({ color: new THREE.Color(1, 0.75, 0.35).multiplyScalar(th.nuit || th.phares ? 4 : 1.6) })); wheel.add(bulbM); disposables.push(bulbM.geometry, bulbM.material);
          const gond = [], gcols = [0xff2bd0, 0x19e6ff, 0xffd23f, 0x7fdc4a, 0xff6a1f, 0x9a6bff];
          for (let k = 0; k < 18; k++) { const gm = new THREE.Mesh(new THREE.BoxGeometry(2.2, 2.4, 2.4), new THREE.MeshStandardMaterial({ color: gcols[k % 6], roughness: 0.4, metalness: 0.2 })); group.add(gm); gond.push(gm); disposables.push(gm.geometry, gm.material); }
          const legs = []; for (const zo of [-3.5, 3.5]) for (const sd of [-1, 1]) { const g = new THREE.CylinderGeometry(0.45, 0.6, hub / Math.cos(0.32), 8); g.translate(0, hub / Math.cos(0.32) / 2, 0); g.rotateZ(-sd * 0.32); g.translate(sd * hub * Math.tan(0.32), 0, zo); legs.push(g); }
          const lg = new THREE.Mesh(mergeGeometries(legs), rimM); lg.position.set(wx, 0, wz); lg.rotation.y = fa; group.add(lg); disposables.push(lg.geometry);
          for (const sd of [-1, 1]) { const [x, z] = L(5, 72 + sd * hub * Math.tan(0.32)); solids.push([x, z, 1.2]); }
          const tmpV = new THREE.Vector3();
          updaters.push((cam, dt, time) => { wheel.rotation.z = time * 0.06; wheel.updateMatrixWorld();
            for (let k = 0; k < 18; k++) { const a = k / 18 * Math.PI * 2 + time * 0.06; tmpV.set(Math.cos(a) * R0, Math.sin(a) * R0 - 1.6, 0).applyAxisAngle(new THREE.Vector3(0, 1, 0), fa); gond[k].position.set(wx + tmpV.x, hub + tmpV.y, wz + tmpV.z); gond[k].rotation.y = fa; } });
          pois.push({ t: 'roue', x: wx, z: wz }); }
        // chapiteaux rayés en arc de cercle, mâts et fanions
        { const tc = [[0xff2bd0, 0xf4f1e8], [0x19e6ff, 0xf4f1e8], [0xffd23f, 0x1c1d24], [0x7fdc4a, 0xf4f1e8], [0xff6a1f, 0xf4f1e8]];
          for (let k = 0; k < 9; k++) { const ang = -2.75 + k * 0.25, lu = Math.cos(ang) * 74, lv = Math.sin(ang) * 74 - 10, [x, z] = L(lu, lv), c = tc[k % 5];
            const base = new THREE.CylinderGeometry(6.5, 6.5, 3.2, 12, 1, true).translate(x, 1.6, z), top = new THREE.ConeGeometry(7.1, 5.5, 12).translate(x, 5.95, z);
            const col = (g) => { const n = g.toNonIndexed(), p = n.attributes.position, a = new Float32Array(p.count * 3), c0 = new THREE.Color(c[0]), c1 = new THREE.Color(c[1]);
              for (let i = 0; i < p.count; i += 3) { const ang2 = Math.atan2(p.getZ(i) - z, p.getX(i) - x), st = Math.floor((ang2 + Math.PI) / (Math.PI * 2) * 12 + 0.5) % 2, cc = st ? c0 : c1; for (let j = 0; j < 3; j++) a.set([cc.r, cc.g, cc.b], (i + j) * 3); }
              n.setAttribute('color', new THREE.BufferAttribute(a, 3)); n.deleteAttribute('uv'); return n; };
            tentG.push(col(base), col(top)); metal.push(colored(new THREE.CylinderGeometry(0.12, 0.12, 3, 6).translate(x, 9.6, z), 0x9aa0aa)); solids.push([x, z, 6.8]); }
          for (let k = 0; k < 28; k++) { const a = k / 28 * Math.PI * 2, x = S.x + Math.cos(a) * 109, z = S.z + Math.sin(a) * 109;
            if (Math.abs(((a - Math.atan2(-uz, -ux)) + Math.PI * 3) % (Math.PI * 2) - Math.PI) < 0.16) continue;   // pas de mât dans l'allée d'accès
            metal.push(colored(new THREE.CylinderGeometry(0.08, 0.1, 9, 6).translate(x, 4.5, z), 0xd0d4dc));
            paint.push(colored(new THREE.PlaneGeometry(1.8, 1.1).translate(0.95, 0, 0).rotateY(a + Math.PI / 2).translate(x, 8.2, z), [0xff2bd0, 0x19e6ff, 0xffd23f][k % 3])); } }
        // podiums des voitures exposées (les voitures sont posées par le jeu)
        S.podiums = [];
        for (const [lu, lv] of [[-70, -34], [-70, 34], [-40, -50], [-40, 50], [-12, 42]]) { const [x, z] = L(lu, lv);
          metal.push(colored(new THREE.CylinderGeometry(4.2, 4.6, 0.7, 32).translate(x, 0.35, z), 0x1a1b22)); neonB.push(colored(new THREE.TorusGeometry(4.45, 0.09, 6, 48).rotateX(Math.PI / 2).translate(x, 0.6, z), 0xffffff)); S.podiums.push([x, 0.72, z]); solids.push([x, z, 3.6]); }
        // foule devant la scène : silhouettes colorées qui sautent en rythme
        { const n = 320, cg = new THREE.CapsuleGeometry(0.28, 1.0, 3, 8).translate(0, 0.78, 0), cm = new THREE.MeshStandardMaterial({ roughness: 0.75 });
          const crowd = new THREE.InstancedMesh(cg, cm, n), d0 = new THREE.Object3D(), pos = [], pal = [0xe8e2d4, 0x22242c, 0x3a5a8a, 0xb4423a, 0x4a7a4a, 0xd8b04a, 0x8a4ab0, 0x19a0c0];
          for (let k = 0; k < n; k++) { const lu = 30 + Math.sqrt(rnd2()) * 30, lv = (rnd2() - 0.5) * (22 + (lu - 30) * 1.4), [x, z] = L(lu, lv); pos.push([x, z, rnd2() * 6.28, 0.85 + rnd2() * 0.3]); crowd.setColorAt(k, new THREE.Color(pal[Math.floor(rnd2() * pal.length)])); }
          group.add(crowd); disposables.push(cg, cm); crowd.userData.caster = true; crowd.frustumCulled = false;   // les positions sont posées plus tard : pas de sphère englobante figée à l'origine
          updaters.push((cam, dt, time) => { if (Math.hypot(cam.position.x - S.x, cam.position.z - S.z) > 450) return;
            for (let k = 0; k < n; k++) { const p = pos[k]; d0.position.set(p[0], Math.max(0, Math.sin(time * 7.85 + p[2])) * 0.35, p[1]); d0.scale.setScalar(p[3]); d0.updateMatrix(); crowd.setMatrixAt(k, d0.matrix); } crowd.instanceMatrix.needsUpdate = true; }); }
        const flush = (arr, m) => { if (arr.length) add(mergeGeometries(arr.map(g => g.index ? g.toNonIndexed() : g)), m); };
        flush(metal, new THREE.MeshStandardMaterial({ vertexColors: true, metalness: 0.7, roughness: 0.38 }));
        flush(paint, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.55, side: THREE.DoubleSide }));
        flush(tentG, new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.7, side: THREE.DoubleSide }));
        const glow = (k) => new THREE.MeshBasicMaterial({ color: new THREE.Color().fromArray(k).multiplyScalar(2.6) });
        for (const g of neonA) g.deleteAttribute('color'); for (const g of neonC) g.deleteAttribute('color');
        flush(neonA, glow([1, 0.17, 0.82])); flush(neonB.map(g => { if (g.attributes.color) g.deleteAttribute('color'); return g; }), glow([0.1, 0.9, 1])); flush(neonC, glow([1, 0.82, 0.25]));
        pois.push({ t: 'festival', x: S.x, z: S.z, nom: S.nom });
      }
    }
    if (T.libre) {
      // balises de bord de route (blanches, bande noire, catadioptre) tous les 50 m, en quinconce
      const bal = [], step = Math.max(1, Math.round(50 / T.ds));
      for (let i = 0; i < T.N; i += step) for (const sd of [-1, 1]) { const o = sd * (HALF + 2.0), x = T.px[i] - T.tz[i] * o, z = T.pz[i] + T.tx[i] * o, ang = Math.atan2(-T.tx[i], -T.tz[i]);
        bal.push(colored(new THREE.BoxGeometry(0.12, 1.0, 0.12).rotateY(ang).translate(x, 0.5, z), 0xe8e8e4), colored(new THREE.BoxGeometry(0.125, 0.2, 0.125).rotateY(ang).translate(x, 0.82, z), 0x121214)); }
      if (bal.length) add(mergeGeometries(bal), new THREE.MeshStandardMaterial({ vertexColors: true, roughness: 0.6, metalness: 0 }));
    }
    if (T.libre && def.ouvert) { /* monde ouvert : pas de clôture, on peut sortir partout */ }
    else if (T.libre) {
      const wood = [];
      for (let i = 0; i < T.N; i += 3) for (const s of [-1, 1]) { const o = s * (HALF + 9); wood.push(box(0.16, 1.2, 0.16, T.px[i] - T.tz[i] * o, 0.6, T.pz[i] + T.tx[i] * o)); }
      for (let i = 0; i < T.N; i += 24) { const o = -(HALF + 6); wood.push(box(0.3, 9, 0.3, T.px[i] - T.tz[i] * o, 4.5, T.pz[i] + T.tx[i] * o), box(2.2, 0.16, 0.16, T.px[i] - T.tz[i] * o, 8.4, T.pz[i] + T.tx[i] * o, Math.atan2(-T.tx[i], -T.tz[i]))); }
      add(mergeGeometries(wood), noisy(new THREE.MeshStandardMaterial({ color: 0x6a5238, roughness: 1 }), 9, 0.4));
      for (const s of [-1, 1]) for (const y of [0.55, 0.95]) add(wall(T, s * (HALF + 9), y, y + 0.1, 1), new THREE.MeshStandardMaterial({ color: 0x6a5540, roughness: 1, side: THREE.DoubleSide }));
    } else {
      const rail = new THREE.MeshStandardMaterial({ color: 0xb8bcc4, metalness: 0.85, roughness: 0.35, side: THREE.DoubleSide, envMapIntensity: 0.8 });
      const posts = [];
      for (const s of [-1, 1]) {
        add(wall(T, s * (HALF + 0.05), 0.38, 0.86, 1), rail);
        add(flat(T, s * (HALF + 0.05), s * (HALF + 0.2), 0.86, 1), rail);
        for (let i = 0; i < T.N; i += 2) { const o = s * (HALF + 0.22); posts.push(box(0.14, 0.86, 0.14, T.px[i] - T.tz[i] * o, 0.43, T.pz[i] + T.tx[i] * o)); }
      }
      add(mergeGeometries(posts), new THREE.MeshStandardMaterial({ color: 0x70747c, metalness: 0.8, roughness: 0.5 }));
      // accotement : gravier et terre tassée sur 3 m derrière la glissière, qui se fond dans l'herbe
      { const gm = new THREE.ShaderMaterial({ transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -2,
          uniforms: Object.assign(gUni(), { tone: { value: new THREE.Color(th.sol ? th.sol.c[3] : 0x6a5a48).lerp(new THREE.Color(0x8a8478), 0.5) } }),
          vertexShader: 'varying vec3 vW; varying vec2 vT; void main(){ vT = uv; vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; gl_Position = projectionMatrix*viewMatrix*w; }',
          fragmentShader: GROUND_GLSL + SH_GLSL + `uniform vec3 tone; varying vec3 vW; varying vec2 vT;
            void main(){ vec2 p = vW.xz; float g1 = gn(p*9.0), g2 = gh(floor(p*22.0)); vec3 alb = tone * (0.7 + 0.5*g1) * (0.85 + 0.3*step(0.7, g2));
              float dist = length(cameraPosition - vW); vec3 col = alb * (amb*0.55 + sunCol*max(sunDir.y, 0.0)*1.3*ombreSoleil(vW, vec3(0.0, 1.0, 0.0)));
              col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
              float a = (1.0 - smoothstep(0.55, 1.0, vT.y + (gn(p*1.3)-0.5)*0.5)) * 0.95;
              gl_FragColor = vec4(col, a);
              #include <tonemapping_fragment>
              #include <colorspace_fragment>
            }` });
        for (const sd of [-1, 1]) { const st = strip(T, (j, s2) => { const o0 = sd * (HALF + 0.25), o1 = sd * (HALF + 3.6);
            return [T.px[j] - T.tz[j] * o0, 0.04, T.pz[j] + T.tx[j] * o0, T.px[j] - T.tz[j] * o1, 0.06, T.pz[j] + T.tx[j] * o1, s2, 0, s2, 1]; });
          const mk = add(st, gm); mk.renderOrder = 0; }
        disposables.push(gm); timed.push(gm); }
      for (let i = 30; i < T.N; i += 46) { const s = rnd() < 0.5 ? -1 : 1, o = s * (HALF + 2.2); adQuads.push({ cx: T.px[i] - T.tz[i] * o, cz: T.pz[i] + T.tx[i] * o, y: 0.5, pw: 9, ph: 2.2, ang: Math.atan2(-T.tx[i], -T.tz[i]) + (s > 0 ? -Math.PI / 2 : Math.PI / 2), cell: 1 + Math.floor(rnd() * 3) }); }
    }
    flushAds(0.9);

    // --- herbe : brins individuels qui suivent la caméra, en deux couches (tapis ras + herbes hautes) ---
    if (th.grass && q.grass > 0) {
      // véhicules qui couchent l'herbe : push = (x, z, rayon, force) autour de chaque véhicule ; trail = (x, z, direction × force) le long du sillage
      bend = { push: Array.from({ length: 6 }, () => new THREE.Vector4(0, 0, 1, 0)), trail: Array.from({ length: 32 }, () => new THREE.Vector4(0, 0, 0, 0)), focus: new THREE.Vector3(0, 0, 0) };
      const layer = (n, S, hgt, wid, tall) => {
        const g = new THREE.InstancedBufferGeometry();
        const base = mergeGeometries([new THREE.PlaneGeometry(wid, 1, 1, 3).translate(0, 0.5, 0), new THREE.PlaneGeometry(wid, 1, 1, 3).translate(0, 0.5, 0).rotateY(Math.PI / 2 * 0.9)]);
        g.index = base.index; g.setAttribute('position', base.attributes.position); g.setAttribute('uv', base.attributes.uv);
        const off = new Float32Array(n * 4);
        for (let i = 0; i < n; i++) { off[i * 4] = rr(-S / 2, S / 2); off[i * 4 + 1] = rr(-S / 2, S / 2); off[i * 4 + 2] = 0; off[i * 4 + 3] = rr(0, 6.28); }
        const attr = new THREE.InstancedBufferAttribute(off, 4); attr.setUsage(THREE.DynamicDrawUsage); g.setAttribute('aOff', attr);
        const hs = new Float32Array(n), hAttr = new THREE.InstancedBufferAttribute(hs, 1); hAttr.setUsage(THREE.DynamicDrawUsage); g.setAttribute('aH', hAttr);   // hauteur du sol sous chaque touffe
        g.instanceCount = n;
        const mat = new THREE.ShaderMaterial({
          side: THREE.DoubleSide, uniforms: Object.assign(gUni(), { hgt: { value: hgt }, tall: { value: tall }, half_: { value: S / 2 }, push: { value: bend.push }, trail: { value: bend.trail }, focus: { value: bend.focus } }),
          vertexShader: GROUND_GLSL + `attribute vec4 aOff; attribute float aH; uniform float hgt; uniform float tall; uniform float half_; uniform vec4 push[6]; uniform vec4 trail[32]; uniform vec3 focus; varying float vFlat;
            varying vec2 vU; varying float vD; varying float vK; varying float vField; varying vec3 vBase; varying vec3 vWp; varying float vCs;
            void main(){ vU = uv; float c = cos(aOff.w), sn = sin(aOff.w);
              vK = gh(aOff.xy*0.37 + 1.3);
              vBase = groundBase(aOff.xy, vField);
              vCs = smoothstep(0.48, 0.72, gf(aOff.xy*0.0045 + vec2(time*0.012, time*0.007)));
              float edge = smoothstep(half_, half_ - 7.0, distance(aOff.xy, cameraPosition.xz));      // disparaît en douceur au bord du tapis
              edge *= smoothstep(0.7, 2.2, distance(aOff.xy, cameraPosition.xz));                       // pas de brin collé à l'objectif
              float h = hgt * mix(0.65 + 0.7*vK, 0.92 + 0.16*vK, vField*tall) * mix(1.0, mix(1.0, 0.78, tall), vField) * edge * aOff.z;   // le blé mûr arrive à hauteur de capot
              // tiges couchées : poussées sur les côtés par la carrosserie, puis laissées à plat dans le sillage
              vec2 lay = vec2(0.0); float flat_ = 0.0;
              if (focus.z > 0.5 && distance(aOff.xy, focus.xy) < 60.0) {
                for (int i = 0; i < 6; i++) { vec2 d = aOff.xy - push[i].xy; float l = length(d); float k = push[i].w * smoothstep(push[i].z, push[i].z*0.4, l); lay += d / max(l, 0.05) * k; flat_ = max(flat_, k); }
                for (int i = 0; i < 32; i++) { vec2 d = aOff.xy - trail[i].xy; float st = length(trail[i].zw); if (st < 0.01) continue; float k = st * smoothstep(1.75, 0.75, length(d)); lay += trail[i].zw / st * k * 1.3 + d * 0.25 * k; flat_ = max(flat_, k); }
              }
              float ll = length(lay); if (ll > 1.0) lay /= ll; flat_ = min(flat_, 1.0);
              float h0 = h; h *= 1.0 - 0.8*flat_; vFlat = flat_;
              vec3 p = position; p.y *= h;
              p = vec3(p.x*c - p.z*sn, p.y, p.x*sn + p.z*c);
              vec3 w = vec3(aOff.x, aH, aOff.y) + p;
              // vent : grandes rafales qui traversent le champ + frémissement
              float gust = gn(w.xz*0.045 + vec2(time*0.55, time*0.3)) * 2.0 - 0.6;
              float sway = gust + 0.35*sin(time*3.3 + w.x*1.1 + w.z*0.9 + vK*6.0);
              float bend = uv.y*uv.y * h * (1.0 + 0.5*vField*tall) * (1.0 - flat_);
              w.x += sway * 0.22 * bend; w.z += sway * 0.13 * bend; w.y -= abs(sway) * 0.05 * bend;
              w.y -= vField * tall * pow(uv.y, 5.0) * h * 0.10; w.x += vField * tall * pow(uv.y, 5.0) * h * 0.08 * (vK - 0.5) * 2.0;   // l'épi, lourd, fait pencher le haut de la tige
              w.xz += lay * uv.y * h0 * 0.85;                                                                                          // la tige se couche
              vWp = w; vec4 mv = viewMatrix * vec4(w, 1.0); vD = -mv.z; gl_Position = projectionMatrix * mv; }`,
          fragmentShader: SH_GLSL + `uniform vec3 sunDir; uniform vec3 sunCol; uniform vec3 amb; uniform vec3 fogColor; uniform float fogDensity;
            varying vec2 vU; varying float vD; varying float vK; varying float vField; varying vec3 vBase; varying vec3 vWp; varying float vCs; varying float vFlat;
            float gh(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
            void main(){
              // chaque carte porte 6 brins : hauteur, courbure et teinte propres à chacun
              float nb = 9.0, lean = (gh(vec2(vK*91.0, 3.0)) - 0.5) * 0.6;
              float u = vU.x - lean*vU.y*vU.y; if (u < 0.0 || u > 1.0) discard;
              float i = floor(u*nb), f = fract(u*nb) - 0.5;
              float seedB = gh(vec2(i*3.7 + vK*91.0, 5.3));
              bool ear = vField > 0.5 && seedB < 0.6;                 // épi de blé
              bool flower = vField < 0.35 && seedB > 0.95;            // fleur des prés
              float hi = 0.45 + 0.55*gh(vec2(i*7.31 + vK*57.0, 1.7)); if (ear) hi = max(hi, 0.82);
              float t = vU.y / hi;
              float wd = 0.47*(1.0 - pow(t, 1.7));
              if (ear && t > 0.6) { float e = (t - 0.6) / 0.28;
                wd = e < 1.0 ? 0.3*(0.7 + 0.3*abs(sin(e*17.0 + abs(f)*5.0)))*smoothstep(0.0, 0.12, e)*(1.0 - 0.45*smoothstep(0.7, 1.0, e))   // grains en chevrons
                  : (min(min(abs(f), abs(f - (t - 0.88)*2.6)), abs(f + (t - 0.88)*2.6)) < 0.045 ? 0.5 : 0.0); }                              // barbes : trois fils fins
              if (flower && t > 0.88) { float fy = (t - 0.94) / 0.06; wd = 0.3 * sqrt(max(0.0, 1.0 - fy*fy)) * (0.75 + 0.25*cos(atan(f, fy*0.3)*5.0)); }   // corolle ronde à cinq pétales
              if (t > 1.0 || abs(f) > wd) discard;
              vec3 tip = mix(vBase*1.45 + vec3(0.03,0.06,0.0), vec3(0.62,0.52,0.26), vField*0.9);
              vec3 alb = mix(vBase*0.5, tip, t) * (0.78 + 0.44*gh(vec2(i, vK*13.0)));
              alb *= 1.0 - 0.3*abs(f)*2.0;                                                        // nervure centrale plus claire
              alb = mix(vec3(dot(alb, vec3(0.3, 0.59, 0.11))), alb, 0.8);                         // vert naturel, moins saturé
              if (ear && t > 0.6) alb = t > 0.88 ? vec3(0.70, 0.60, 0.32) : vec3(0.60, 0.46, 0.19) * (0.7 + 0.45*abs(sin((t - 0.6)*60.0 + abs(f)*5.0)));   // grains dorés, barbes pâles
              if (flower && t > 0.88) { float fc = gh(vec2(seedB*31.0, i)); alb = fc < 0.4 ? vec3(0.85,0.06,0.04) : fc < 0.65 ? vec3(0.95,0.93,0.86) : fc < 0.85 ? vec3(0.95,0.78,0.12) : vec3(0.55,0.36,0.85); }
              vec3 V = normalize(cameraPosition - vWp);
              float back = pow(max(dot(-V, sunDir), 0.0), 3.0);                                    // contre-jour : la lumière traverse les brins
              float sheen = pow(max(dot(reflect(-sunDir, vec3(0.0,1.0,0.0)), V), 0.0), 9.0);       // reflet du soleil sur les brins
              float shd = ombreSoleil(vWp, vec3(0.0, 1.0, 0.0));
              vec3 col = alb * (amb*0.55 + sunCol*(0.5 + 0.6*t)*(1.0 - 0.45*vCs)*shd) + tip*sunCol*(back*0.6 + sheen*0.25)*t*shd;
              col *= 1.0 - 0.28*vFlat;                                                             // herbe écrasée : plus sombre, montre son envers
              col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*vD*vD));
              gl_FragColor = vec4(col, 1.0);
              #include <tonemapping_fragment>
              #include <colorspace_fragment>
            }`,
        });
        const mesh = new THREE.Mesh(g, mat); mesh.frustumCulled = false; mesh.layers.set(1); group.add(mesh); disposables.push(g, mat, base); timed.push(mat);
        let first = true;
        updaters.push((cam, dt, time, hint) => {
          const fx = cam.position.x, fz = cam.position.z; let dirty = false;
          for (let i = 0; i < n; i++) {
            const k4 = i * 4; let x = off[k4], z = off[k4 + 1], moved = first;
            while (x - fx > S / 2) { x -= S; moved = true; } while (x - fx < -S / 2) { x += S; moved = true; }
            while (z - fz > S / 2) { z -= S; moved = true; } while (z - fz < -S / 2) { z += S; moved = true; }
            if (!moved) continue;
            const j = T.nearest(x, z, hint, 30), sl = T.lateral(x, z, j), lat = Math.abs(sl);
            off[k4] = x; off[k4 + 1] = z; off[k4 + 2] = lat < HALF + (T.libre ? 1.3 : 1.0) || lakeDepth(x, z) > 0.02 || inFest(x, z) ? 0 : REG ? grassReg(x, z) : 1; hs[i] = ground ? ground(x, z, sl) - 0.1 : 0; dirty = true;
          }
          first = false;
          if (dirty) { attr.needsUpdate = true; hAttr.needsUpdate = true; }
        });
      };
      const dens = th.grass.dens || 1;
      const ow = def.ouvert ? (q.lite ? 1.25 : 1.6) : 1;                                                  // monde ouvert : on roule dedans, prairie plus fournie
      layer(Math.floor(q.grass * 2 * dens * ow), def.ouvert ? 52 : 46, (th.grass.h || 1.3) * 0.34, 1.5, 0);   // tapis ras et dense
      layer(Math.floor(q.grass * dens * ow), def.ouvert ? 80 : 72, th.grass.h || 1.3, 1.9, 1);                 // herbes hautes
    }
    group.add(new THREE.HemisphereLight(new THREE.Color().fromArray(th.sky[1]), gcol, (th.ambI ?? 1.5) * (sombre ? 1 : 0.8)));
    const sunL = new THREE.DirectionalLight(new THREE.Color().fromArray(th.sun.col), (th.sunI ?? 2.6) * (sombre ? 1 : 1.2)); sunL.position.copy(sunV).multiplyScalar(100); group.add(sunL); sunLight = sunL;
  }

  // --- route réfléchissante ---
  const curbHex = stripeCol;
  const roadGeo = strip(T, (j, s) => {
    const o = HALF + (T.libre ? 2.4 : 0.7);
    return [T.px[j] + T.tz[j] * o, -(T.pz[j] - T.tx[j] * o), 0, T.px[j] - T.tz[j] * o, -(T.pz[j] + T.tx[j] * o), 0, -o, s, o, s];
  });
  const sunDir = th.sun ? new THREE.Vector3().fromArray(th.sun.dir).normalize() : new THREE.Vector3(0, 1, 0);
  const road = new Reflector(roadGeo, {
    textureWidth: 512, textureHeight: 256, clipBias: 0.003, multisample: 0,
    shader: {
      uniforms: { color: { value: null }, tDiffuse: { value: null }, textureMatrix: { value: null }, fogColor: { value: FOG }, fogDensity: { value: th.dens }, half_: { value: HALF },
        lamps: { value: new THREE.Vector4(0,0,0,0) },
        laneW: { value: T.libre ? 40 : 4.5 }, curbOn: { value: T.libre ? 0 : 1 }, wet: { value: th.rain === true ? 1 : th.wet ?? 1 }, day: { value: city && !th.jourVille ? 0 : 1 },
        time: { value: 0 }, rainK: { value: th.rain === true ? (th.orage ? 1 : 0.65) : 0 }, dry: { value: !th.rain && !th.nuit && (!city || th.jourVille) ? 1 : 0 },
        amb: { value: city && !th.jourVille ? new THREE.Color(th.c).lerp(new THREE.Color(0.55, 0.5, 0.9), 0.6).multiplyScalar(0.94) : new THREE.Color().fromArray(th.sky[1]).multiplyScalar(0.9) },
        sunDir: { value: sunDir }, sunCol: { value: th.sun ? new THREE.Color().fromArray(th.sun.col).multiplyScalar(th.sun.road ?? 1) : new THREE.Color(0, 0, 0) },
        offCol: { value: city ? new THREE.Color(0.02, 0.02, 0.03) : new THREE.Color(th.ground).multiplyScalar(0.5) },
        curbCol: { value: curbHex.clone().multiplyScalar(city ? 0.45 : 0.7) }, regA: { value: NOREG }, regB: { value: NOREG }, regO: { value: new THREE.Vector3(0, 0, 1) } },
      vertexShader: ROAD_VERT, fragmentShader: `#define TAPS ${q.taps}\n` + ROAD_FRAG,
    },
  });
  Object.assign(road.material.uniforms, SH);
  if (REG) { road.material.uniforms.regA.value = REG.texA; road.material.uniforms.regB.value = REG.texB; road.material.uniforms.regO.value = REG.o; }
  // téléphone : le reflet de la route (toute la scène dessinée une deuxième fois) n'est recalculé qu'une image sur deux
  if (q.lite) { const ob = road.onBeforeRender; let fr = 0; road.onBeforeRender = function (...a) { if ((fr++ & 1) === 0) ob.apply(this, a); }; }   // le Reflector clone ses uniformes : on remet les objets partagés de l'ombre
  road.rotation.x = -Math.PI / 2; road.frustumCulled = false; road.renderOrder = 5;
  group.add(road); disposables.push(roadGeo, road.material);

  // --- pluie ou neige : gouttes calculées par la carte graphique ---
  // Chaque goutte est un petit rectangle tourné vers la caméra et étiré selon sa vitesse relative à la voiture
  // (flou de mouvement) : à l'arrêt elles tombent, à 200 km/h elles filent vers la caméra. Elles vivent dans une boîte
  // de 64 m autour de la caméra (repliée sur elle-même), s'estompent de près et de loin, et s'illuminent sous les éclairs.
  let rain = null;
  if (th.rain) {
    const sand = th.rain === 'sable', snow = th.rain === 'neige' || sand, heavy = !!(th.orage || th.tempete), n = Math.round((sand ? 9000 : snow ? (heavy ? 7000 : 2600) : heavy ? 9000 : 4200) * (q.rainK ?? 1));
    const seed = new Float32Array(n * 4 * 4), corner = new Float32Array(n * 4 * 2), idx = new Uint32Array(n * 6);
    for (let i = 0; i < n; i++) {
      const a = rnd(), b = rnd(), c = rnd(), d = rnd();
      for (let k = 0; k < 4; k++) { seed.set([a, b, c, d], (i * 4 + k) * 4); corner.set([k & 1 ? 1 : -1, k >> 1], (i * 4 + k) * 2); }
      idx.set([i * 4, i * 4 + 1, i * 4 + 2, i * 4 + 1, i * 4 + 3, i * 4 + 2], i * 6);
    }
    const g = new THREE.BufferGeometry(); g.setAttribute('seed', new THREE.BufferAttribute(seed, 4)); g.setAttribute('corner', new THREE.BufferAttribute(corner, 2)); g.setIndex(new THREE.BufferAttribute(idx, 1));
    g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(n * 4 * 3), 3));
    const tint = city ? new THREE.Color(th.fog).lerp(new THREE.Color(th.lamp || 0xffffff), 0.55).multiplyScalar(1.5) : new THREE.Color().fromArray(th.sky[2]).lerp(new THREE.Color(0xffffff), 0.4);
    const mat = new THREE.ShaderMaterial({
      transparent: true, depthWrite: false, fog: false, side: THREE.DoubleSide,
      uniforms: { time: { value: 0 }, wind: { value: new THREE.Vector2() }, camVel: { value: new THREE.Vector3() }, fall: { value: sand ? 1.2 : snow ? (heavy ? 6 : 3.2) : heavy ? 34 : 26 },
        box: { value: 64 }, grain: { value: sand ? 0.35 : 1 }, hgt: { value: sand ? 10 : 26 }, snow: { value: snow ? 1 : 0 }, col: { value: sand ? new THREE.Color(0.95, 0.68, 0.4) : snow ? new THREE.Color(1.1, 1.1, 1.15) : tint }, alpha: { value: sand ? 0.55 : snow ? 0.85 : heavy ? 0.5 : 0.36 }, flash: { value: 0 } },
      vertexShader: `attribute vec4 seed; attribute vec2 corner; uniform float time; uniform vec2 wind; uniform vec3 camVel; uniform float fall; uniform float grain; uniform float box; uniform float hgt; uniform float snow; uniform float flash;
        varying vec2 vC; varying float vA;
        void main(){
          float sp = fall * (0.75 + 0.5*seed.w);
          vec3 v = vec3(wind.x, -sp, wind.y);
          if (snow > 0.5) { v.x += sin(time*1.3 + seed.w*40.0) * 0.9; v.z += cos(time*1.1 + seed.w*23.0) * 0.9; }
          vec3 p;
          p.y = hgt - mod(seed.y*hgt + sp*time, hgt);
          p.xz = seed.xz*box + v.xz*time;
          p.xz = cameraPosition.xz + mod(p.xz - cameraPosition.xz + box*0.5, box) - box*0.5;
          vec3 rel = v - camVel;                                   // vitesse vue depuis la caméra
          float rl = length(rel) + 1e-3; vec3 dir = rel / rl;
          float L = snow > 0.5 ? clamp(length(wind) * 0.02, 0.06, 0.8) : clamp(rl * 0.028, 0.25, 4.5);   // flou de mouvement (exposition ~1/35 s)
          vec3 toCam = cameraPosition - p; float dist = length(toCam);
          vec3 side = normalize(cross(dir, toCam / dist));
          float w = snow > 0.5 ? (0.035 + 0.03*seed.w) * grain : max(0.006, dist*0.0016);
          vec3 wp = p - dir * L * corner.y + side * w * corner.x;
          if (snow > 0.5) wp = p - dir * L * corner.y + (side * corner.x + normalize(cross(side, toCam)) * (corner.y*2.0 - 1.0)) * w;
          vC = vec2(corner.x, corner.y);
          vA = smoothstep(0.6, 3.0, dist) * (1.0 - smoothstep(box*0.3, box*0.5, dist)) * (snow > 0.5 ? 1.0 : clamp(0.006 / w * 3.0, 0.25, 1.0)) * (0.6 + 0.4*seed.w) * (1.0 + flash*2.5);
          gl_Position = projectionMatrix * viewMatrix * vec4(wp, 1.0);
        }`,
      fragmentShader: `uniform vec3 col; uniform float alpha; uniform float snow; varying vec2 vC; varying float vA;
        void main(){
          float a;
          if (snow > 0.5) { vec2 q = vec2(vC.x, vC.y*2.0 - 1.0); a = smoothstep(1.0, 0.2, length(q)); }
          else a = (1.0 - vC.x*vC.x) * mix(1.0, 0.15, vC.y);       // tête de la goutte plus nette, traîne qui s'efface
          gl_FragColor = vec4(col, a * alpha * vA);
          #include <colorspace_fragment>
        }`,
    });
    rain = new THREE.Mesh(g, mat);
    rain.frustumCulled = false; rain.layers.set(1); rain.renderOrder = 20;
    group.add(rain); disposables.push(g, mat);
  }
  // cam : caméra ; vx, vz : vitesse de la voiture suivie ; wx, wz : vent
  const updateRain = (cam, dt, vx, vz, wx = 0, wz = 0) => {
    road.material.uniforms.time.value += dt;
    if (!rain || !rain.visible) return;
    const u = rain.material.uniforms; u.time.value += dt; u.wind.value.set(wx, wz); u.camVel.value.set(vx, 0, vz);
  };

  let env = null;
  const capture = (scene) => {
    env = captureEnv(renderer, scene, new THREE.Vector3(T.px[4], 1.6, T.pz[4]), q.env, road, city ? new THREE.Color(th.fog).multiplyScalar(0.5) : new THREE.Color(th.ground).multiplyScalar(0.6));
    return env;
  };
  const update = (cam, dt, time, hint) => { sky.position.set(cam.position.x, 0, cam.position.z); for (const u of updaters) u(cam, dt, time, hint); };   // le ciel suit la caméra (sinon il disparaît loin du centre)
  const dispose = () => { for (const d of disposables) d.dispose && d.dispose(); road.dispose && road.dispose(); if (env) env.dispose(); };
  const regions = REG ? def.regions.map(r => { const f = r.f0 + ((((r.f1 - r.f0) % 1) + 1) % 1) / 2, i = Math.floor((f % 1) * T.N); return Object.assign({}, r, { x: T.px[i], z: T.pz[i], i }); }) : null;
  return { regions, regionOf: REG ? REG.ofIdx : null, regionAt: REG ? REG.at : null, sunLight, pois, sites, bounds: { cx, cz, R }, heightAt: (x, z) => ground ? ground(x, z, 999) : 0, ground, solids, lakeDepth: (x, z) => lakeDepth(x, z), lakes: lakeList, T, group, fog, road, rain, updateRain, update, captureEnv: capture, dispose, theme: th, bend, fieldAt, day: (!city && !th.nuit) || !!th.jourVille, lights: th.phares ?? city, sun: th.sun ? [th.sun.dir[0], th.sun.dir[2]] : null,
    sunDir: th.sun ? new THREE.Vector3().fromArray(th.sun.dir).normalize() : null, sunCol: th.sun ? new THREE.Color().fromArray(th.sun.col) : null };
}
