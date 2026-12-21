// Nuit Néon — boucle de jeu, conduite, adversaires, modes de jeu et menus.
import * as THREE from 'three';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';
import { ShaderPass } from 'three/addons/postprocessing/ShaderPass.js';
import { OutputPass } from 'three/addons/postprocessing/OutputPass.js';
import { FXAAShader } from 'three/addons/shaders/FXAAShader.js';
import { TRACKS, ROUTE_LIBRE, ROUTE_LIGNE, ROUTE_MONDE, ambiance, COUPES, GP_POINTS } from './tracks.js';
import { buildLine } from './ligne.js';
import { buildWorld, makeTrack, canvasTex } from './world.js';
import { buildArena, ARENA, TEAM_COL } from './arena.js';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import { CARS, STAT_KEYS, PAINTS, physFromStats, kmhDe, createCar, resolveModels, setPaint, animateCar, disposeCar, setLod, setGhost } from './cars.js';
import { TRAFIC, TRAFIC_PAINTS } from './carlist.js';
import { FX, Skids } from './fx.js';
import * as music from './music.js';
import { CHAMPS, REGLES_BASE, defautCustom, borner, circuitDe } from './custom.js';
import * as audio from './audio.js';
import { attachSun, updateSun, shadowize, SH } from './rendu.js';
import { drawRadar, WorldMap, mapImage } from './carte.js';
import { voix, setVoix } from './voix.js';
window.__voix = (id) => voix(id, 3);

const $ = (id) => document.getElementById(id);
const clamp = THREE.MathUtils.clamp;
const wrap = (a) => { while (a > Math.PI) a -= 2 * Math.PI; while (a < -Math.PI) a += 2 * Math.PI; return a; };
const store = {
  get(k, d) { try { const v = localStorage.getItem('nn_' + k); return v ? JSON.parse(v) : d; } catch (e) { return d; } },
  set(k, v) { try { localStorage.setItem('nn_' + k, JSON.stringify(v)); } catch (e) { /* stockage indisponible */ } },
};
const params = new URLSearchParams(location.search);

// ---------- réglages sauvegardés ----------
// essai rapide d'un modèle sans toucher à la liste : ?modele=models/fichier.glb (et &rotY=3.14 si besoin)
if (params.get('modele')) CARS.unshift({ id: 'essai', nom: 'Essai', modele: params.get('modele'), rotY: params.has('rotY') ? +params.get('rotY') : undefined, couleur: 0xb9bec9, stats: { vmax: 7, accel: 7, mania: 6, adher: 6 } });
const tuning = store.get('tuning', {});
const opts = Object.assign({ voix: true, qual: 'auto', autoGas: false, son: true, vue: 'ext', musique: 'alea', volMus: 0.5, ligne: false }, store.get('opts', {}));
if (opts.v !== 2) { opts.autoGas = false; opts.v = 2; }
if (!opts.radio) opts.radio = opts.musique === 'off' ? 'off' : 'neon';
const setup = Object.assign({ track: 0, diff: 1, laps: 3, bots: 7, team: 2, dur: 180, route: 'libre', obst: 1, amb: 'def' }, store.get('setup', {}));
// économie : crédits gagnés en jouant, véhicules achetés, niveaux de réglage débloqués, paliers du moteur extrême
const ecoSaved = store.get('eco', null);
const eco = Object.assign({ cash: 3000, owned: {}, caps: {}, extreme: 0 }, ecoSaved || {});
if (!ecoSaved) { const cid = store.get('car', null); if (cid) eco.owned[cid] = true; }   // la voiture déjà choisie reste acquise
const owned = (def) => !def.prix || !!eco.owned[def.id];
const saveEco = () => store.set('eco', eco);
const cr = (n) => Math.round(n).toLocaleString('fr-FR') + ' CR';
const EXTREMES = [[500, 2000], [1000, 6000], [2500, 15000], [5000, 30000], [10000, 60000]];   // [km/h, prix]
// circuits de l'atelier : trois emplacements, ajoutés à la suite des circuits du jeu
const NB_BASE = TRACKS.length, THEMES = TRACKS.map(t => t.theme), THEME_NOMS = TRACKS.map(t => t.nom);
const customs = store.get('customs', null) || [0, 1, 2].map(defautCustom);
function syncCustoms() { TRACKS.length = NB_BASE; customs.forEach((c, i) => TRACKS.push(circuitDe(c, i, THEMES))); }
syncCustoms();
let RU = REGLES_BASE;   // règles physiques du circuit en cours
const best = store.get('best3', {}); // records (route élargie)
let selCar = params.get('modele') ? 0 : Math.max(0, CARS.findIndex(c => c.id === store.get('car', CARS[0].id)));
if (params.get('q')) opts.qual = params.get('q');
setup.track = clamp(setup.track | 0, 0, TRACKS.length - 1);
const carTune = (def) => { const t = tuning[def.id] || {}; return { vmaxKmh: Math.min(t.vmaxKmh || 0, eco.extreme), accelX: eco.extreme ? t.accelX || 1 : 1 }; };
const carStats = (def) => Object.assign({}, def.stats, (tuning[def.id] || {}).stats);
const carColor = (def) => (tuning[def.id] && tuning[def.id].couleur !== undefined) ? tuning[def.id].couleur : def.couleur;
const DIFFS = [
  { nom: 'Facile', speed: 0.80, corner: 0.60 }, { nom: 'Normal', speed: 0.88, corner: 0.74 },
  { nom: 'Difficile', speed: 0.95, corner: 0.87 }, { nom: 'Expert', speed: 1.0, corner: 0.97 },
  { nom: 'Légende', speed: 1.0, corner: 1.03, bonus: 1.07 },   // adversaires un peu plus puissants que leur voiture
];
const BOT_NAMES = ['Kaïto', 'Luna', 'Rex', 'Mila', 'Zéphyr', 'Nova', 'Axel', 'Iris', 'Oslo', 'Vega', 'Niko', 'Jade'];
const ITEM_NAMES = { turbo: 'Turbo', missile: 'Missile', huile: "Flaque d'huile", bouclier: 'Bouclier', eclair: 'Éclair', aimant: 'Aimant', saut: 'Super saut', mine: 'Mine', onde: 'Onde de choc',
  fantome: 'Fantôme', geant: 'Géant', gel: 'Gel', teleport: 'Téléporteur', triple: 'Triple missile', nitro: 'Nitro', bombe: 'Bombe', tornade: 'Tornade', feu: 'Traînée de feu', drone: 'Drone foudroyant', mini: 'Rétrécisseur', encre: "Jet d'encre" };
const DIFF_GAIN = [0.7, 1, 1.3, 1.6, 2];

// ---------- rendu ----------
const app = $('app'), canvas = $('view');
const renderer = new THREE.WebGLRenderer({ canvas, antialias: false, powerPreference: 'high-performance', preserveDrawingBuffer: params.has('shot') });
renderer.toneMapping = THREE.ACESFilmicToneMapping;
renderer.toneMappingExposure = 0.95;
renderer.shadowMap.enabled = true; renderer.shadowMap.type = THREE.PCFSoftShadowMap; renderer.shadowMap.autoUpdate = false;   // une seule mise à jour de l'ombre par image (pas une de plus pour le reflet de la route)
const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(55, 1, 0.1, 2500);
camera.layers.enable(1);
const fx = new FX(scene), skids = new Skids(scene), scratches = new Skids(scene, 500);
scratches.mesh.material.opacity = 0.6; scratches.mesh.material.polygonOffset = true; scratches.mesh.material.polygonOffsetFactor = -2;

const QUALITY = {
  // shadow : carte d'ombre du soleil (res : définition, size : demi-côté couvert en m, all : arbres et décor projettent aussi)
  ultra: { pr: 2, refl: 0.75, bloom: true, msaa: 4, taps: 11, env: 512, rain: true, rainK: 1.2, grass: 8000, terrain: 170, shadow: { res: 4096, size: 150, all: true }, sharp: 0.4 },
  haute: { pr: 2, refl: 0.55, bloom: true, msaa: 4, taps: 9, env: 256, rain: true, rainK: 1, grass: 6000, terrain: 170, shadow: { res: 2048, size: 105, all: true }, sharp: 0.35 },
  // lite : téléphone (post-traitement allégé, reflet de la route une image sur deux, sol simplifié)
  moyenne: { pr: 1.25, refl: 0.33, bloom: true, msaa: 0, taps: 5, env: 128, rain: true, rainK: 0.5, grass: 2400, terrain: 120, shadow: { res: 1024, size: 50, all: false }, sharp: 0, fxaa: true, lite: true },
  basse: { pr: 1, refl: 0.25, bloom: false, msaa: 0, taps: 3, env: 64, rain: true, rainK: 0.25, grass: 900, terrain: 90, lite: true },
};
const isTouch = matchMedia('(pointer: coarse)').matches;
// au clavier, les boutons tactiles disparaissent (et le compte-tours passe dans le coin) ; un toucher de l'écran les fait revenir
addEventListener('keydown', () => app.classList.add('kb')); addEventListener('touchstart', () => app.classList.remove('kb'), { passive: true });
let qName = 'moyenne', Q = QUALITY.moyenne, dyn = 1;
function pickQuality() { qName = opts.qual === 'auto' ? (isTouch ? 'moyenne' : 'haute') : (QUALITY[opts.qual] ? opts.qual : 'moyenne'); Q = QUALITY[qName]; dyn = opts.qual === 'auto' && isTouch ? 0.85 : 1; }
pickQuality();

let composer = null, finalPass = null, bloomPass = null, fxaaPass = null;
function setupPost() {
  if (composer) { composer.dispose(); composer.renderTarget1.dispose(); composer.renderTarget2.dispose(); composer = null; }
  if (!Q.bloom) return;
  const rt = new THREE.WebGLRenderTarget(4, 4, { type: THREE.HalfFloatType, samples: Q.msaa });
  composer = new EffectComposer(renderer, rt);
  composer.addPass(new RenderPass(scene, camera));
  bloomPass = new UnrealBloomPass(new THREE.Vector2(256, 256), 0.42, 0.6, 1.0); composer.addPass(bloomPass);
  finalPass = new ShaderPass({
    uniforms: { tDiffuse: { value: null }, amt: { value: 0 }, time: { value: 0 }, pluie: { value: 0 }, brume: { value: 0 }, jour: { value: 0 }, rayons: { value: 0.6 }, vit: { value: 0 }, pousse: { value: 0 }, sunPos: { value: new THREE.Vector2() }, sunVis: { value: 0 }, sunCol: { value: new THREE.Color() }, aspect: { value: 1 }, px: { value: new THREE.Vector2(1 / 1280, 1 / 720) }, sharp: { value: Q.sharp ?? 0.3 } },
    vertexShader: 'varying vec2 vUv; void main(){ vUv=uv; gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.); }',
    fragmentShader: `#define BLUR ${Q.lite ? 4 : 8}
#define RAYS ${Q.lite ? 7 : 18}
` + `uniform sampler2D tDiffuse; uniform float amt; uniform float time; uniform float pluie; uniform float brume; uniform float jour; uniform float rayons; uniform float vit; uniform float pousse; uniform vec2 sunPos; uniform float sunVis; uniform vec3 sunCol; uniform float aspect; uniform vec2 px; uniform float sharp; varying vec2 vUv;
      float hsh(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
      // gouttes de pluie sur l'objectif : chaque case de la grille porte une goutte qui glisse et dévie l'image comme une lentille
      vec3 gouttes(vec2 uv, float sc, float sp){ vec2 g = uv*vec2(sc*aspect, sc); float col = floor(g.x); g.y += time*sp*(0.5 + hsh(vec2(col, 3.0))) ; vec2 id = floor(g); vec2 f = fract(g) - 0.5;
        float n = hsh(id + 11.0); vec2 o = (vec2(hsh(id + 3.1), hsh(id + 7.7)) - 0.5) * 0.55; float rr = 0.07 + 0.13*n; float dd = length(f - o);
        float m = smoothstep(rr, rr*0.25, dd) * step(0.5, n); return vec3((f - o) * m, m); }
      void main(){ vec2 c = vec2(0.5,0.56); vec2 uvp = vUv; float goutte = 0.0;
        if (pluie > 0.0) { vec3 g1 = gouttes(vUv, 7.0, 0.05), g2 = gouttes(vUv + 0.37, 13.0, 0.11); uvp -= (g1.xy*0.22 + g2.xy*0.12) * pluie; goutte = clamp(g1.z + g2.z*0.7, 0.0, 1.0) * pluie;
          uvp.x += sin(vUv.y*60.0 + time*3.0) * 0.0012 * pluie; }                                  // ruissellement
        uvp = c + (uvp - c) * (1.0 - pousse * 0.05 * length(uvp - c));                            // le boost aspire l'image vers le centre
        vec2 d = uvp - c; float r = length(d*vec2(1.0,1.25));
        float k = smoothstep(0.28, 0.85, r) * 0.05 * amt;
        k += smoothstep(0.2, 0.9, r) * 0.05 * pousse;
        vec3 col = vec3(0.); for(int i=0;i<BLUR;i++){ float t = float(i)/float(BLUR - 1); col += texture2D(tDiffuse, uvp - d*k*t).rgb; } col /= float(BLUR);
        float ca = 0.006 + 0.012*pousse; col.r = mix(col.r, texture2D(tDiffuse, uvp - d*ca*r).r, 0.7); col.b = mix(col.b, texture2D(tDiffuse, uvp + d*ca*r).b, 0.7);
        // netteté : on renforce le micro-contraste (gravillons, joints, détails des carrosseries) sans halo autour des contours forts
        if (sharp > 0.0) { vec3 c0 = texture2D(tDiffuse, uvp).rgb, nb = (texture2D(tDiffuse, uvp + vec2(px.x, 0.0)).rgb + texture2D(tDiffuse, uvp - vec2(px.x, 0.0)).rgb + texture2D(tDiffuse, uvp + vec2(0.0, px.y)).rgb + texture2D(tDiffuse, uvp - vec2(0.0, px.y)).rgb) * 0.25;
          vec3 dl = (c0 - nb) / (1.0 + dot(c0, vec3(0.3, 0.59, 0.11))); col += clamp(dl, -0.12, 0.12) * (1.0 + dot(c0, vec3(0.3, 0.59, 0.11))) * sharp * (1.0 - 0.7*clamp(amt + pousse, 0.0, 1.0)); }
        col += goutte * 0.05;                                                                     // reflet clair dans chaque goutte
        if (vit > 0.0) { float a = atan(d.y, d.x); float ln = hsh(vec2(floor(a*46.0), floor(time*24.0))); col += vec3(0.9, 0.95, 1.0) * step(0.94, ln) * smoothstep(0.3, 0.75, r) * vit * 0.16; }   // traits de vitesse
        if (sunVis > 0.0) {
          // le soleil n'éblouit que s'il est visible : on regarde la luminosité de l'image à son emplacement (masqué par un arbre, il disparaît)
          float occ = 0.0; for (int i = 0; i < 5; i++) { vec2 o = vec2(float(i - 2)*0.006, float(i - 2)*0.004); occ += smoothstep(2.8, 5.5, dot(texture2D(tDiffuse, sunPos + o).rgb, vec3(0.33))); } occ /= 5.0;
          vec2 sd = (vUv - sunPos) * vec2(aspect, 1.0); float sl = length(sd);
          vec3 fl = sunCol * (exp(-sl*5.0)*0.45 + exp(-sl*28.0)*0.8);                          // halo
          fl += sunCol * exp(-abs(sd.y)*90.0) * exp(-abs(sd.x)*2.2) * 0.35;                    // traînée horizontale
          vec2 axis = vec2(0.5) - sunPos;
          for (int i = 0; i < 4; i++) { float k = 0.55 + float(i)*0.45; vec2 gp = sunPos + axis * k * 2.0; float gs = 0.025 + 0.03*float(i);
            float gd = length((vUv - gp) * vec2(aspect, 1.0)); vec3 gc = i == 0 ? vec3(0.9,0.5,0.2) : i == 1 ? vec3(0.3,0.6,0.9) : i == 2 ? vec3(0.6,0.9,0.4) : vec3(0.9,0.3,0.6);
            fl += gc * sunCol * smoothstep(gs, gs*0.6, gd) * 0.07 + gc * sunCol * smoothstep(gs*0.15, 0.0, abs(gd - gs)) * 0.05; }   // reflets dans les lentilles
          col += fl * occ * sunVis;
          // rayons de soleil : on remonte vers le soleil en accumulant ce qui est très lumineux (le ciel entre les arbres, les nuages)
          vec2 dl = (sunPos - vUv) / 18.0; vec2 sp2 = vUv; float acc = 0.0, wt = 1.0;
          for (int i = 0; i < RAYS; i++) { sp2 += dl * (18.0 / float(RAYS)); vec3 sc = texture2D(tDiffuse, sp2).rgb; acc += smoothstep(1.1, 2.6, dot(sc, vec3(0.33))) * wt; wt *= 0.92; }
          col += sunCol * acc / 18.0 * 0.5 * rayons * sunVis;
        }
        // air chargé de pluie : la lumière se diffuse, les noirs se voilent légèrement, les couleurs s'adoucissent
        if (brume > 0.0) { vec3 halo = (texture2D(tDiffuse, uvp + vec2(0.004, 0.0)).rgb + texture2D(tDiffuse, uvp - vec2(0.004, 0.0)).rgb + texture2D(tDiffuse, uvp + vec2(0.0, 0.007)).rgb + texture2D(tDiffuse, uvp - vec2(0.0, 0.007)).rgb) * 0.25;
          col = mix(col, halo, 0.2*brume); col += halo * 0.025 * brume; float l2 = dot(col, vec3(0.3,0.59,0.11)); col = mix(col, vec3(l2), 0.08*brume); }
        col *= 1.0 - 0.45*smoothstep(0.4, 1.0, r);
        col *= 1.0 + (hsh(vUv*731.0 + fract(time)*17.0) - 0.5) * 0.07;
        // étalonnage « cinéma » : vibrance (les couleurs ternes gagnent plus que les vives), ombres légèrement froides et hautes lumières chaudes,
        // courbe en S douce (noirs profonds, hautes lumières qui respirent)
        float lum = dot(col, vec3(0.2126,0.7152,0.0722)); float mx = max(col.r, max(col.g, col.b)), mn = min(col.r, min(col.g, col.b)), st = (mx - mn) / (mx + 1e-4);
        col = mix(vec3(lum), col, mix(1.12, 1.04, jour) + 0.22*(1.0 - st));
        col *= mix(vec3(0.95, 0.99, 1.06), vec3(1.05, 1.0, 0.93), smoothstep(0.03, 1.4, lum));
        col *= 0.90 + 0.16*smoothstep(0.0, 1.1, lum);
        gl_FragColor = vec4(col,1.); }`,
  });
  composer.addPass(finalPass);
  composer.addPass(new OutputPass());
  fxaaPass = null; if (Q.fxaa) { fxaaPass = new ShaderPass(FXAAShader); composer.addPass(fxaaPass); }   // anticrénelage quand il n'y a pas de MSAA
}
let W = 1, H = 1;
function applySize() {
  W = Math.max(1, app.clientWidth); H = Math.max(1, app.clientHeight);
  const pr = Math.max(0.5, Math.min(window.devicePixelRatio || 1, Q.pr) * dyn);
  renderer.setPixelRatio(pr); renderer.setSize(W, H, false);
  if (composer) { composer.setPixelRatio(pr); composer.setSize(W, H); finalPass.uniforms.px.value.set(1 / (W * pr), 1 / (H * pr)); if (fxaaPass) fxaaPass.material.uniforms.resolution.value.set(1 / (W * pr), 1 / (H * pr)); }
  if (world && world.road) world.road.getRenderTarget().setSize(Math.max(64, Math.floor(W * pr * Q.refl)), Math.max(64, Math.floor(H * pr * Q.refl)));
  fx.setScale(H * pr);
  camera.aspect = W / H; camera.updateProjectionMatrix();
}
new ResizeObserver(() => applySize()).observe(app);

// ---------- monde ----------
let world = null, T = null, worldKey = '';
function ensureWorld(key) {
  const base = key; key = key === 'arena' ? key : key + '|' + setup.amb;
  if (worldKey === key) return;
  if (world) { scene.remove(world.group); world.dispose(); }
  fx.clear();
  const bd = base === 'libre' ? ROUTE_LIBRE : base === 'ligne' ? ROUTE_LIGNE : base === 'monde' ? ROUTE_MONDE : TRACKS[+base];
  world = key === 'arena' ? buildArena(renderer, Q) : buildWorld(Object.assign({}, bd, { theme: ambiance(bd.theme, setup.amb) }), renderer, Q);
  T = world.T || null; worldKey = key;
  // monde ouvert : grille des arbres et rochers (cases de 8 m) pour les collisions
  G.solid = null;
  if (T && T.def.ouvert && world.solids) { G.solid = new Map(); for (const o of world.solids) { const k = Math.floor(o[0] / 8) + ',' + Math.floor(o[1] / 8); if (!G.solid.has(k)) G.solid.set(k, []); G.solid.get(k).push(o); } }
  scene.add(world.group); scene.fog = world.fog;
  renderer.setClearColor(world.fog ? world.fog.color : 0x000000);   // si un bout de ciel manque, on voit la brume et jamais du noir
  scene.environment = null;
  scene.environment = world.captureEnv(scene);
  // ombres du soleil : de jour, quand la lumière est franche (pas dans le brouillard, la tempête ou la nuit)
  { const th = world.theme || {}, ok = Q.shadow && world.day && world.sunLight && (th.ombre ?? 0.6) >= 0.35 && th.rain !== true;
    attachSun(ok ? world.sunLight : null, Q.shadow); if (ok) shadowize(world.group, Q.shadow.all); }
  if (world.rain) world.rain.visible = Q.rain;
  if (world.day) fx.setTint(0.82, 0.82, 0.84); else fx.setTint(0.42, 0.42, 0.5);
  // couleur de ce que les roues soulèvent au bord de la piste : terre, sable ou neige selon le décor
  { const th = world.theme, lum = world.day ? 1 : 0.5; G.soilKind = th && th.sol ? th.sol.kind : -1;
    if (G.soilKind >= 0) { const c = new THREE.Color(th.sol.c[G.soilKind === 0 ? 3 : 1]); G.soil = [c.r * lum, c.g * lum, c.b * lum]; } }
  applySize();
}

// ---------- état de la partie ----------
// G.type : 'race' (course), 'items' (course à bonus), 'free' (balade libre), 'foot' (foot en voiture), 'demo' (fond du menu)
const G = { puddles: [], lens: 0, soil: [0.4, 0.35, 0.3], soilKind: -1, line: null, type: 'demo', boost: true, drain: 30, regen: 7, score: [0, 0], freeze: 0, timeLeft: 0, boxes: [], shots: [], oils: [], traffic: [], obst: [], bombs: [], tornados: [], dist: 0, ended: false, dr: { cur: 0, total: 0, hold: 0 }, paid: false, sonic: false };
const objs = new THREE.Group(); scene.add(objs);
const trail = [];   // sillage du joueur dans l'herbe : les tiges restent couchées derrière lui
let cars = [], player = null, raceTime = 0, mode = 'loading', countT = 0, countN = 0, finishOrder = 0;
const tmp = { x: 0, z: 0 };
const ball = { x: 0, y: 2, z: 0, vx: 0, vy: 0, vz: 0, last: null };
function clearGame() {
  for (const c of cars) { scene.remove(c.vis.root); disposeCar(c.vis); }
  for (const t of G.traffic) { scene.remove(t.vis.root); disposeCar(t.vis); }
  cars = []; player = null; G.traffic = [];
  while (objs.children.length) { const o = objs.children.pop(); if (o.geometry && !o.userData.shared) o.geometry.dispose(); }
  for (const sw of G.show || []) disposeCar(sw.vis); G.show = []; G.boxes = []; G.shots = []; G.oils = []; G.obst = []; G.bombs = []; G.tornados = []; G.puddles = []; G.line = null; trail.length = 0; fx.clear(); skids.clear(); scratches.clear();
}
function makeCarEntity(def, paint, isPlayer, name, skill) {
  const vis = createCar(def, paint);
  if (vis.beam) vis.beam.visible = !!world.lights;
  vis.lights = !!world.lights;
  vis.wet = world.arena ? 0 : (world.theme.wet ?? 1);
  vis.root.rotation.order = 'YXZ';
  if (vis.neon) vis.neon.visible = !!world.lights;
  const phys = physFromStats(carStats(def), isPlayer ? carTune(def) : null, isPlayer ? def.sur || 1 : Math.min(def.sur || 1, CARS[selCar].sur || 1)), kv = RU.vitesse;
  phys.vmax *= kv; phys.accel *= kv; phys.brake *= Math.max(1, kv); phys.grip *= RU.adherence * Math.max(1, kv) * (world.theme && world.theme.orage ? 0.82 : 1);   // sous l'orage, la piste détrempée accroche moins
  const c = { def, vis, phys, lat: 0, aquaT: 0, pud: null, dmg: 0, popN: 0, popT: 0, exhT: 0, gasPrev: 0, wheat: 0, yawK: 0, ghostT: 0, giantT: 0, iceT: 0, magnetT: 0, nitroT: 0, scale: 1, driftA: 0, mass: def.moto ? 0.35 : Math.max(0.6, vis.half * vis.len / 2.1), sk: [null, null, null, null, null, null], scr: null, rubT: 0, driftT: 0, miniT: 0, inkT: 0, fireT: 0, fireD: 0, fly: !!def.vol, drifting: false, x: 0, z: 0, h: 0, y: 0, vy: 0, pitch: 0, v: 0, u: 0, steer: 0, idx: 0, lap: 0, total: 0,
    lapStart: 0, bestLap: 0, finished: false, finishTime: 0, rank: 0, isPlayer, name, yaw: 0, lon: 0, braking: false, onWall: false, slip: 0,
    boost: 100, boosting: false, turboT: 0, spinT: 0, spinA: 0, shieldT: 0, item: null, team: 0, goals: 0, jumps: 0, prevJump: false, prevUse: false, gear: 0,
    ai: { off: 0, base: 0, t: 1, skill, itemT: 0, role: 'att', jumpT: 0 } };
  addFlames(vis);
  if (Q.shadow) { shadowize(vis.root, true); if (vis.shadow) vis.shadow.material.opacity = Math.min(vis.shadow.material.opacity, 0.55); }   // la tache sous la voiture ne garde que le contact au sol
  scene.add(vis.root); cars.push(c);
  return c;
}
function placeOnGrid(c, slot) {
  const row = Math.floor(slot / 3), col = slot % 3, off = (col - 1) * 4.6;
  const idx = T.N - Math.round((8 + row * 9 + col * 2.2) / T.ds);
  T.point(idx, off, tmp);
  c.x = tmp.x; c.z = tmp.z; c.h = T.heading(idx); c.idx = ((idx % T.N) + T.N) % T.N; c.total = c.idx - T.N; c.lap = 0;
  c.ai.off = c.ai.base = off; c.ai.t = 1 + slot * 0.4;
}
function gridUp(withPlayer, nBots) {
  clearGame();
  const sk = DIFFS[setup.diff], order = [];
  for (let i = 0; i < nBots; i++) order.push((selCar + 1 + i % (CARS.length - 1)) % CARS.length);   // autant d'entrées que d'adversaires, sans jamais reprendre la voiture du joueur
  const used = new Set(withPlayer ? [carColor(CARS[selCar])] : []);
  const n = nBots + (withPlayer ? 1 : 0);
  for (let s = 0; s < n; s++) {
    const isP = withPlayer && s === n - 1, di = isP ? selCar : order[s];
    let paint = carColor(CARS[di]);
    if (!isP && used.has(paint)) paint = PAINTS.find(p => !used.has(p)) ?? PAINTS[s % PAINTS.length];
    used.add(paint);
    const c = makeCarEntity(CARS[di], paint, isP, isP ? 'Toi' : BOT_NAMES[s % BOT_NAMES.length], sk);
    placeOnGrid(c, s);
    if (!isP && sk.bonus) { c.phys.vmax *= sk.bonus; c.phys.accel *= sk.bonus; c.phys.grip *= sk.bonus; }
    if (isP) player = c;
  }
  raceTime = 0; finishOrder = 0;
}

// ---------- adversaires en course ----------
function aiInput(c, dt) {
  const P = c.phys, sk = c.ai.skill, N = T.N, ai = c.ai, lim = T.def.ouvert ? T.half + 0.6 : T.limit;
  ai.t -= dt; if (ai.t < 0) { ai.t = 2 + Math.random() * 4; ai.base = (Math.random() * 2 - 1) * (lim - 2.6); }
  const kA = T.k[(c.idx + Math.round((14 + c.v * 0.5) / T.ds)) % N];
  let target = clamp(ai.base * 0.6 + clamp(kA * 70, -1, 1) * lim * 0.5, -(lim - 1.6), lim - 1.6);
  const myLat = T.lateral(c.x, c.z, c.idx);
  let slow = 0;
  for (const o of cars) {
    if (o === c) continue;
    let d = o.total - c.total; d = ((d % N) + N * 1.5) % N - N / 2;
    const dm = d * T.ds;
    if (dm > -1 && dm < 16) {
      const ol = T.lateral(o.x, o.z, o.idx);
      if (Math.abs(ol - myLat) < 2.6) {
        target = clamp(ol + (myLat >= ol ? 3.4 : -3.4), -(lim - 1.4), lim - 1.4);
        if (Math.abs(target - ol) < 2.4) target = clamp(ol + (ol > 0 ? -3.4 : 3.4), -(lim - 1.4), lim - 1.4);
        if (dm < 6.5 && c.v > o.v) slow = 0.5;
      }
    }
  }
  // monde ouvert : les pilotes roulent dans leur voie (à droite), doublent par la gauche quand la voie d'en face est libre
  if (ai.free) {
    const fh = -Math.sin(c.h), fz2 = -Math.cos(c.h); let block = 0, oncoming = false;
    for (const t of G.traffic) { const dx = t.x - c.x, dz = t.z - c.z, f = fh * dx + fz2 * dz; if (f < -4 || f > 140) continue; const l = T.lateral(t.x, t.z, c.idx);
      if (t.dir > 0 && f < 45 && Math.abs(l - 2.3) < 2.2) block = Math.max(block, 1 - f / 45); if (t.dir < 0 && Math.abs(l + 2.3) < 2.6) oncoming = true; }
    for (const o of cars) { if (o === c || o.out) continue; const dx = o.x - c.x, dz = o.z - c.z, f = fh * dx + fz2 * dz; if (f > 0 && f < 30 && Math.abs(T.lateral(o.x, o.z, c.idx) - myLat) < 2.4 && o.v < c.v - 1) block = Math.max(block, 1 - f / 30); }
    if (block > 0 && !oncoming) { ai.pass = 2.5; } else if (ai.pass > 0) ai.pass -= dt;
    target = ai.pass > 0 && !oncoming ? -2.3 : ai.ev && block === 0 ? clamp(ai.base, -3.4, 3.4) : 2.3;
    slow = block > 0 && (oncoming || ai.pass <= 0) ? block : 0;
  }
  // évite les flaques d'huile
  for (const o of G.oils) { const d = ((o.idx - c.idx) % N + N) % N; if (d < 14 && Math.abs(o.lat - myLat) < 2.6) target = clamp(o.lat + (myLat >= o.lat ? 3.6 : -3.6), -(lim - 1.4), lim - 1.4); }
  for (const o of G.obst) { if (o.def.zone || o.state) continue; const d = ((o.idx - c.idx) % N + N) % N; if (d < 20 && Math.abs(o.lat - myLat) < o.def.r + 1.7) target = clamp(o.lat + (myLat >= o.lat ? 1 : -1) * (o.def.r + 2.5), -(lim - 1.4), lim - 1.4); }
  ai.off += clamp(target - ai.off, -2.6 * dt, 2.6 * dt);
  const la = 7 + Math.abs(c.v) * 0.42;
  T.point(c.idx + Math.round(la / T.ds), ai.off, tmp);
  const want = Math.atan2(-(tmp.x - c.x), -(tmp.z - c.z));
  const steer = clamp(-wrap(want - c.h) * 2.4, -1, 1);
  let vT = P.vmax * sk.speed, straight = true;
  const scan = Math.min(110, Math.ceil((c.v * c.v / (2 * P.brake) + 14) / T.ds));
  for (let m = 0; m <= scan; m++) {
    const kk = Math.abs(T.k[(c.idx + m) % N]);
    if (kk < 1e-4) continue;
    const vc2 = P.grip * sk.corner / kk + 2 * P.brake * 0.75 * (m * T.ds);
    if (vc2 < vT * vT) { vT = Math.sqrt(vc2); straight = false; }
  }
  let gas = 1, brake = 0;
  if (c.v > vT + 0.4) { gas = 0; brake = clamp((c.v - vT) / 3, 0.15, 1); } else if (c.v > vT - 0.6) gas = 0.4;
  if (slow) { gas = Math.min(gas, 0.2); brake = Math.max(brake, slow * 0.4); }
  if (ai.stuck > 0) { ai.stuck -= dt; return { steer: -steer, gas: 0, brake: 1 }; }
  if (Math.abs(c.v) < 1.2 && raceTime > 2) { ai.still = (ai.still || 0) + dt; if (ai.still > 1.2) { ai.stuck = 0.9; ai.still = 0; } } else ai.still = 0;
  // boost en ligne droite
  if (straight && gas === 1 && c.boost > 70 && Math.random() < dt * 0.5 * (0.4 + sk.speed)) ai.boostOn = true;
  if (!straight || c.boost < 8) ai.boostOn = false;
  // objets
  let use = false;
  if (c.item) { ai.itemT -= dt; if (ai.itemT <= 0) use = true; }
  return { steer, gas, brake, boost: !!ai.boostOn, use };
}

// ---------- physique d'un véhicule ----------
const velOf = (c) => { const sh = Math.sin(c.h), ch = Math.cos(c.h); return [-sh * c.v + ch * c.u, -ch * c.v - sh * c.u]; };
const setVel = (c, vx, vz) => { const sh = Math.sin(c.h), ch = Math.cos(c.h); c.v = -sh * vx - ch * vz; c.u = ch * vx - sh * vz; };
function stepCar(c, inp, dt) {
  const P = c.phys;
  if (c.spinT > 0) { c.spinT -= dt; c.spinA += dt * 10; inp = { steer: 0, gas: 0, brake: 0.25 }; if (c.spinT <= 0) c.spinA = 0; }
  if (c.shieldT > 0) c.shieldT -= dt; if (c.aquaT > 0) c.aquaT -= dt;
  if (c.ghostT > 0) c.ghostT -= dt; if (c.giantT > 0) c.giantT -= dt; if (c.iceT > 0) c.iceT -= dt; if (c.magnetT > 0) c.magnetT -= dt; if (c.nitroT > 0) c.nitroT -= dt;
  if (c.miniT > 0) c.miniT -= dt; if (c.inkT > 0) c.inkT -= dt; if (c.fireT > 0) c.fireT -= dt;
  const sc = c.giantT > 0 ? 1.75 : c.miniT > 0 ? 0.55 : 1; c.scale += (sc - c.scale) * Math.min(1, 6 * dt);
  if (c.inkT > 0 && !c.isPlayer) inp = Object.assign({}, inp, { steer: clamp(inp.steer + Math.sin(raceTime * 7 + c.x) * 0.5, -1, 1), gas: inp.gas * 0.8 });   // aveuglé par l'encre, un adversaire zigzague
  const rate = inp.steer === 0 ? 7 : 4.5;
  c.steer += clamp(inp.steer - c.steer, -rate * dt, rate * dt);
  let boosting = false;
  if (c.turboT > 0 || c.nitroT > 0) { c.turboT -= dt; boosting = true; }
  else if (inp.boost && c.boost > 1 && G.boost) { boosting = true; c.boost = Math.max(0, c.boost - G.drain * dt); }
  else if (G.regen) c.boost = Math.min(100, c.boost + G.regen * dt);
  c.boosting = boosting;
  const bk = RU.boost * (c.nitroT > 0 ? 2.4 : 1);
  const vmax = P.vmax * (boosting ? 1 + 0.25 * bk : 1) * (c.miniT > 0 ? 0.72 : 1), acc = P.accel + (boosting ? Math.max(14, P.accel * 0.6) * bk : 0), air = c.y > 0.01 && !c.fly;   // une voiture volante garde sa poussée en l'air
  let v = c.v; const v0 = v;
  const gas = boosting ? 1 : (inp.gas || 0), brake = inp.brake || 0;
  if (!air) {
    if (gas > 0 && v > -0.5) v += acc * gas * (1 - Math.pow(Math.max(0, v) / vmax, 2)) * dt;
    if (brake > 0) { if (v > 0.5) v = Math.max(0, v - P.brake * brake * dt); else v = Math.max(-9, v - 7 * brake * dt); }
    // frein moteur et résistance de l'air (ramenée à la vitesse de pointe du véhicule, pour rester la même à 300 comme à 10 000 km/h)
    if (gas <= 0 && brake <= 0) { const kd = 72 / Math.max(72, P.vmax), d = (4.5 + 0.0016 * kd * kd * v * v) * dt; v = Math.abs(v) < d ? 0 : v - Math.sign(v) * d; }
    if (gas > 0 && v < -0.5) v = Math.min(0, v + 14 * dt);
  } else {
    // en l'air : le boost pousse dans l'axe du nez, ce qui permet de voler
    if (boosting) { v = Math.min(P.vmax * 1.3, v + 30 * Math.cos(c.pitch) * dt); c.vy += 30 * Math.sin(c.pitch) * dt; }
    v -= v * 0.12 * dt;
  }
  const sp = Math.abs(v);
  let yaw, excess = 0, drift = false;
  if (!air) {
    // dérapage (frein à main) : l'arrière décroche, la voiture pivote plus vite qu'elle ne tourne et glisse vers l'extérieur
    drift = !!inp.drift && sp > 7 && v > 0;
    const grip = P.grip * (c.iceT > 0 ? 0.16 : 1) * (c.aquaT > 0 ? 0.5 : 1);
    const yawMax = Math.min(P.steer * Math.min(1, sp / 7) * (drift ? 1.15 : 1), grip * (drift ? 1.85 : 1.3) / Math.max(sp, 1));
    yaw = c.steer * yawMax * (v < 0 ? -1 : 1);
    excess = Math.max(0, Math.abs(yaw) * sp - grip * (drift ? 1.85 : 1));
    c.u -= Math.sign(yaw) * excess * 0.9 * dt;
    if (drift) c.u += (-c.steer * Math.min(7, sp * 0.14) - c.u) * Math.min(1, 3 * dt);   // l'arrière chasse : légère glissade vers l'extérieur
    else c.u *= Math.exp(-(c.iceT > 0 ? 0.8 : 3.5) * dt);
    v -= Math.sign(v) * (excess * 0.25 + (drift ? 6 * Math.abs(c.steer) : 0)) * dt;
  } else yaw = c.steer * 1.9;
  // angle de dérive affiché : le nez pointe vers l'intérieur du virage pendant que la voiture glisse
  c.driftA += ((drift ? -c.steer * 0.55 * Math.min(1, sp / 22) : 0) - c.driftA) * Math.min(1, (drift ? 4 : 6) * dt);
  c.slip = excess; c.drifting = drift && Math.abs(c.driftA) > 0.12;
  // mini-turbo : plus le dérapage dure, plus la poussée à la sortie est longue (étincelles bleues, orange puis violettes)
  if (c.drifting) c.driftT += dt;
  else if (c.driftT > 0) { const lv = c.driftT > 2.2 ? 3 : c.driftT > 1.2 ? 2 : c.driftT > 0.5 ? 1 : 0; if (lv && !c.onWall) { c.turboT = Math.max(c.turboT, [0, 0.5, 1.0, 1.7][lv]); if (c.isPlayer) { audio.beep(700 + lv * 220, 0.09); flash(['', 'Mini-turbo', 'Super turbo', 'Ultra turbo'][lv]); } } c.driftT = 0; }
  c.h = wrap(c.h - yaw * dt + c.yawK * dt); c.yawK *= Math.exp(-5 * dt);
  const sh = Math.sin(c.h), ch = Math.cos(c.h);
  c.x += (-sh * v + ch * c.u) * dt; c.z += (-ch * v - sh * c.u) * dt;
  c.v = v;
  const foot = G.type === 'foot';
  if (foot) {
    const jd = inp.jump && !c.prevJump; c.prevJump = !!inp.jump;
    if (jd && c.jumps < 2) { c.vy = (c.jumps === 0 ? 10 : 8.5) * RU.saut; c.jumps++; c.y = Math.max(c.y, 0.02); }
  }
  // voiture volante : le bouton VOL la fait monter (jusqu'à 9 m), elle redescend en planant
  if (c.fly && inp.fly && c.y < 9) { c.vy = Math.min(7, c.vy + 40 * dt); if (c.y <= 0) c.y = 0.02; }
  if (c.y > 0 || c.vy > 0) {
    c.vy -= 24 * RU.gravite * (c.fly ? (c.vy < 0 ? 0.3 : 0.6) : 1) * dt; c.y += c.vy * dt; if (c.fly && c.vy < -5) c.vy = -5;
    const tp = foot ? (inp.jump ? 1.0 : (c.vy < 0 ? -0.2 : 0.12)) : clamp(Math.atan2(c.vy, Math.max(14, sp)) * 0.8, -0.45, 0.45);
    c.pitch += (tp - c.pitch) * Math.min(1, 5 * dt);
    if (foot && c.y > ARENA.ceil - 1.6) { c.y = ARENA.ceil - 1.6; c.vy = Math.min(0, c.vy); }
    if (c.y <= 0) { if (c.vy < -7 && !c.fly) c.landed = -c.vy; c.y = 0; c.vy = 0; c.pitch = 0; c.jumps = 0; }
  }
  if (foot) arenaConstrain(c, dt); else trackConstrain(c, dt);
  c.lon = (c.v - v0) / dt; c.yaw = yaw; c.braking = brake > 0.05 && v0 > 0.5;
}
// choc contre un mur : la vitesse perpendiculaire rebondit (amortie), le frottement ralentit le long du mur, le nez se remet dans l'axe
function hitWall(c, nx, nz, dt, sp) {
  // nx, nz : normale du mur, pointant vers l'extérieur du terrain
  let [vx, vz] = velOf(c);
  const vn = vx * nx + vz * nz;
  if (vn > 0) {
    vx -= 1.22 * vn * nx; vz -= 1.22 * vn * nz;
    const tx = -nz, tz = nx, vt = vx * tx + vz * tz, fr = Math.min(Math.abs(vt), 0.3 * vn);
    vx -= Math.sign(vt) * fr * tx; vz -= Math.sign(vt) * fr * tz;
    if (vn > 2.5) {
      c.bump = Math.max(c.bump || 0, Math.min(1.2, vn / 16));
      const n = Math.min(14, vn * 0.6); for (let k = 0; k < n; k++) fx.spark(c.x + nx * c.vis.half, 0.5, c.z + nz * c.vis.half, vx * 0.4, 1.5, vz * 0.4);
      if (c.isPlayer) audio.thud(vn / 24);
      if (vn > 9) c.dmg = Math.min(3, c.dmg + vn / 18);
      // l'impact fait pivoter la voiture selon le côté touché
      const side = Math.cos(c.h) * nx - Math.sin(c.h) * nz;
      c.yawK = clamp(c.yawK + side * Math.min(2, vn * 0.08) * Math.sign(c.v || 1), -3, 3);
    }
    setVel(c, vx, vz);
  }
  c.v *= Math.exp(-(0.45 + 0.9 * Math.max(0, vn) / Math.max(4, Math.abs(c.v))) * dt);   // la tôle frotte : plus on appuie contre le mur, plus on ralentit
  const fx_ = -Math.sin(c.h) * Math.sign(c.v || 1), fz_ = -Math.cos(c.h) * Math.sign(c.v || 1), into = fx_ * nx + fz_ * nz;
  if (into > 0) {
    let tx = fx_ - nx * into, tz = fz_ - nz * into; const tl = Math.hypot(tx, tz);
    if (tl > 0.05) { tx /= tl; tz /= tl; const th = Math.atan2(-tx * Math.sign(c.v || 1), -tz * Math.sign(c.v || 1)); c.h = wrap(c.h + wrap(th - c.h) * Math.min(1, 3.5 * dt)); }
  }
  c.onWall = true; void sp;
}
// monde ouvert : hauteur du sol sous un point (la route et ses abords sont à plat, les collines commencent à 34 m)
function groundAt(x, z, idx) { return T && T.def.ouvert && world && world.ground ? world.ground(x, z, T.lateral(x, z, idx)) : 0; }
function trackConstrain(c, dt) {
  const prev = c.idx, N = T.N, sp = Math.abs(c.v);
  c.idx = T.nearest(c.x, c.z, c.idx);
  const d = T.lateral(c.x, c.z, c.idx), i = c.idx;
  c.offroad = false; c.lat = d;
  // le mur s'arrête au ras de la carrosserie : une moto passe plus près qu'une voiture
  const lim = T.libre ? T.limit : Math.max(1, T.half - 0.06 - c.vis.half * c.scale);
  if (Math.abs(d) > lim) {
    const s = Math.sign(d), push = Math.abs(d) - lim;
    T.point(i, s * (lim + c.vis.half * c.scale + 0.02), tmp); c.wx = tmp.x; c.wz = tmp.z;
    c.x -= -T.tz[i] * s * push; c.z -= T.tx[i] * s * push;
    hitWall(c, -T.tz[i] * s, T.tx[i] * s, dt, sp);
  } else {
    c.onWall = false;
    if (T.libre && Math.abs(d) > T.half + 0.4) { c.offroad = true; if (sp > 14) c.v -= c.v * (T.def.ouvert ? 0.3 : 1.3 + 0.9 * c.wheat) * dt; } // l'herbe freine, le blé haut encore plus
  }
  if (G.solid) {
    // arbres et rochers : on rebondit dessus
    const D = discs(c), fxh = -Math.sin(c.h), fzh = -Math.cos(c.h), ix = Math.floor(c.x / 8), iz = Math.floor(c.z / 8);
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) { const L = G.solid.get((ix + a) + ',' + (iz + b)); if (!L) continue;
      for (const o of L) { if (c.y > o[2] * 3) continue;
        for (const off of D.offs) { const px = c.x + fxh * off, pz = c.z + fzh * off, dx = o[0] - px, dz = o[1] - pz, dd = Math.hypot(dx, dz), m = o[2] + D.r; if (dd >= m || dd < 1e-3) continue;
          const nx = dx / dd, nz = dz / dd; c.x -= nx * (m - dd); c.z -= nz * (m - dd); c.wx = o[0] - nx * o[2]; c.wz = o[1] - nz * o[2]; hitWall(c, nx, nz, dt, sp); break; } } }
    // pente : on ralentit en montée, on prend de la vitesse en descente
    if (c.gPitch) c.v -= 9.8 * Math.sin(c.gPitch) * dt;
    // dans l'eau : la résistance augmente vite avec la profondeur
    if (c.water > 0.05) { c.v -= c.v * (0.7 + 2.6 * Math.min(1, c.water)) * dt; c.offroad = true; }
  }
  if (T.libre) { c.total = c.idx; if (prev !== c.idx && c.isPlayer) { let dd = c.idx - prev; if (dd > N / 2) dd -= N; if (dd < -N / 2) dd += N; G.dist += Math.abs(dd) * T.ds; } return; }
  if (prev > N * 0.75 && c.idx < N * 0.25) { c.lap++; onLap(c); }
  else if (prev < N * 0.25 && c.idx > N * 0.75) c.lap--;
  c.total = (c.lap - 1) * N + c.idx;
}
function arenaConstrain(c, dt) {
  const A = ARENA, m = 1.4, sp = Math.abs(c.v);
  const inGoal = Math.abs(c.x) < A.goalW - 1.3 && c.y < A.goalH - 2;
  const zmax = inGoal ? A.hz + A.goalD - 1.6 : A.hz - m;
  let hit = false;
  if (Math.abs(c.x) > A.hx - m) { const s = Math.sign(c.x); c.x = s * (A.hx - m); hitWall(c, s, 0, dt, sp); hit = true; }
  if (Math.abs(c.z) > zmax) { const s = Math.sign(c.z); c.z = s * zmax; hitWall(c, 0, s, dt, sp); hit = true; }
  if (Math.abs(c.z) > A.hz - m && Math.abs(c.x) > A.goalW - 1.3 && inGoal === false && Math.abs(c.z) > A.hz) { c.x = Math.sign(c.x) * (A.goalW - 1.3); }
  if (!hit) c.onWall = false;
}
// Collisions : chaque véhicule est une suite de disques le long de sa caisse. Au contact, on sépare les deux véhicules selon leur masse,
// on échange de la quantité de mouvement le long de la normale (avec rebond et frottement) et le point d'impact fait pivoter chacun.
function discs(c) { const k = c.scale || 1, r = Math.max(0.45, c.vis.half * 0.95) * k, L = Math.max(0, c.vis.len * k - r); return { r, offs: L < 0.3 ? [0] : c.vis.moto ? [-L, L] : [-L, 0, L] }; }
function collidePair(a, b) {
  if (Math.abs(a.y - b.y) > 1.6) return;
  const reach = Math.max(a.vis.len, a.vis.half, .45) * (a.scale || 1) + Math.max(b.vis.len, b.vis.half, .45) * (b.scale || 1);
  if ((a.x-b.x)**2 + (a.z-b.z)**2 >= reach*reach) return;
  const A = discs(a), B = discs(b), sa = Math.sin(a.h), ca = Math.cos(a.h), sb = Math.sin(b.h), cb = Math.cos(b.h);
  let pen = 0, nx = 0, nz = 0, px = 0, pz = 0;
  for (const fa of A.offs) for (const fb of B.offs) {
    const ax = a.x - sa * fa, az = a.z - ca * fa, dx = b.x - sb * fb - ax, dz = b.z - cb * fb - az, d2 = dx*dx + dz*dz;
    if (d2 >= (A.r + B.r - pen)**2) continue;
    const d = Math.sqrt(d2);
    pen = A.r + B.r - d;
    // Centres confondus : séparer latéralement, même à l'arrêt.
    nx = d > 1e-6 ? dx/d : ca;
    nz = d > 1e-6 ? dz/d : -sa;
    px = ax + nx * (A.r - pen/2);
    pz = az + nz * (A.r - pen/2);
  }
  if (!pen) return;
  const ma = a.mass * (a.scale || 1) ** 3, mb = b.rail ? Infinity : b.mass * (b.scale || 1) ** 3, im = 1 / ma + 1 / mb;
  // Bras de levier avant correction de pénétration et inertie de lacet.
  const ax = px-a.x, az = pz-a.z, bx = px-b.x, bz = pz-b.z;
  const ia = 3 / (ma * (a.vis.len**2 + a.vis.half**2) * (a.scale || 1)**2);
  const ib = b.rail ? 0 : 3 / (mb * (b.vis.len**2 + b.vis.half**2) * (b.scale || 1)**2);
  a.x -= nx * pen / ma / im; a.z -= nz * pen / ma / im;
  if (!b.rail) { b.x += nx * pen / mb / im; b.z += nz * pen / mb / im; }
  const [avx, avz] = velOf(a), [bvx, bvz] = b.rail ? [-sb * b.v, -cb * b.v] : velOf(b);
  // carrosseries qui se frottent : étincelles au point de contact tant que les deux glissent l'une contre l'autre
  { const slide = Math.abs((bvx - avx) * -nz + (bvz - avz) * nx); if (slide > 3) { a.rubT = 0.12; if (!b.rail) b.rubT = 0.12; if (Math.random() < 0.6) fx.ember(px, 0.55 + a.y, pz, (avx + bvx) * 0.35, 1, (avz + bvz) * 0.35); } }
  const an = az*nx - ax*nz, bn = bz*nx - bx*nz;
  const tx = -nz, tz = nx, at = az*tx - ax*tz, bt = bz*tx - bx*tz;
  const wb = b.rail ? 0 : b.yawK;
  const rel = (bvx-avx)*nx + (bvz-avz)*nz + wb*bn - a.yawK*an;
  if (rel >= 0) return;
  // Peu de rebond au pas. La rotation absorbe une partie du choc décentré.
  const restitution = 0.18 * clamp((-rel - 0.5)/4, 0, 1);
  const j = -(1 + restitution)*rel / (im + ia*an*an + ib*bn*bn);
  const slip = (bvx-avx)*tx + (bvz-avz)*tz + wb*bt - a.yawK*at + j*(ia*an*at + ib*bn*bt);
  const jt = clamp(-slip / (im + ia*at*at + ib*bt*bt), -0.38*j, 0.38*j);
  const ix = nx*j + tx*jt, iz = nz*j + tz*jt;
  setVel(a, avx - ix/ma, avz - iz/ma);
  a.yawK = clamp(a.yawK - ia*(an*j + at*jt), -3, 3);
  if (b.rail) {
    if (-rel > 1.5 && b.stun <= 0) { b.stun = 1.6; b.cur *= 0.5; }
  } else {
    setVel(b, bvx + ix/mb, bvz + iz/mb);
    b.yawK = clamp(b.yawK + ib*(bn*j + bt*jt), -3, 3);
  }
  const hit = j / Math.min(ma, mb);                                                  // variation de vitesse du plus léger, en m/s
  if (hit > 8) { a.dmg = Math.min(3, a.dmg + hit / 16); if (!b.rail) b.dmg = Math.min(3, b.dmg + hit / 16); }
  if (hit > 1.5) { const n = Math.min(16, hit * 0.9); for (let k = 0; k < n; k++) fx.spark(px, 0.55 + a.y, pz, (avx + bvx) * 0.2, 2, (avz + bvz) * 0.2); }
  for (const c of [a, b]) if (c.isPlayer) { c.bump = Math.max(c.bump || 0, Math.min(1, hit / 14)); audio.thud(hit / 20); if (b.rail && hit > 3) flash('Attention à la circulation'); }
  // un géant envoie valser ce qu'il touche
  if (a.giantT > 0 && !(b.giantT > 0) && !b.rail && b.spinT <= 0) strike(b, false); else if (b.giantT > 0 && !(a.giantT > 0) && a.spinT <= 0) strike(a, false);
}
function collide(list) {
  for (let i = 0; i < list.length; i++) { const a = list[i]; if (a.ghostT > 0) continue;
    for (let j = i + 1; j < list.length; j++) if (!(list[j].ghostT > 0)) collidePair(a, list[j]);
    for (const t of G.traffic) collidePair(a, t); }
}
function onLap(c) {
  if (G.type === 'demo') { if (c.lap > 1) c.lap = 1; return; }
  if (c.finished) return;
  if (c.lap >= 2) {
    const lt = raceTime - c.lapStart;
    if (!c.bestLap || lt < c.bestLap) c.bestLap = lt;
    if (c.isPlayer) {
      const id = TRACKS[setup.track].id;
      const rec = (G.type === 'race' || G.type === 'chrono') && (!best[id] || lt < best[id]);
      if (rec) { best[id] = lt; store.set('best3', best); }
      flash((rec ? 'Record du circuit ' : 'Tour ') + fmt(lt));
    }
  }
  c.lapStart = raceTime;
  if (c.lap > G.laps) {
    c.finished = true; c.finishTime = raceTime; c.rank = ++finishOrder;
    if (c.isPlayer) finishRace();
  } else if (c.isPlayer && c.lap === G.laps && G.laps > 1) flash('Dernier tour');
}
const standings = () => cars.slice().sort((a, b) => {
  if (a.out || b.out) return a.out && b.out ? a.rank - b.rank : a.out ? 1 : -1;      // éliminés en bas du classement
  return (a.finished && b.finished) ? a.rank - b.rank : a.finished ? -1 : b.finished ? 1 : b.total - a.total; });

// ---------- élimination : toutes les 20 secondes, le dernier est éliminé ----------
const ELIM_DELAI = 20;
function stepElim(dt) {
  G.elimT -= dt;
  if (player && !player.out && G.elimT < 5.5 && mode === 'race') flash('Élimination dans ' + Math.ceil(G.elimT) + ' s');
  if (G.elimT > 0) return;
  G.elimT = ELIM_DELAI;
  const alive = standings().filter(c => !c.out);
  const last = alive[alive.length - 1];
  last.out = true; last.rank = alive.length; last.vis.root.visible = false;
  audio.boom(0.7); fx.burst(last.x, 1, last.z, 3.5, 1.2, 0.3, 80, 18); for (let i = 0; i < 10; i++) fx.smoke(last.x, 1, last.z, 0, 3, 0, 2, 0.4, 1.6);
  if (last.isPlayer) return finishElim(false);
  flash(last.name + ' est éliminé');
  if (alive.length - 1 === 1) { player.rank = 1; finishElim(true); }
}
function finishElim(win) {
  mode = 'finished';
  $('rtitle').textContent = win ? 'Victoire !' : 'Éliminé';
  $('rsub').textContent = win ? 'Dernier survivant après ' + fmtShort(raceTime) : 'Tu termines ' + ordinal(player.rank) + ' sur ' + cars.length;
  fillResults(); show('results'); showGains(); audio.engine(null); audio.skid(0); audio.scrape(0);
}

// ---------- course à bonus : caisses, missiles, flaques, boucliers ----------
let bombGeo = null, bombMat = null, tornGeo = null, tornMat = null, droneGeo = null, droneMat = null, mineGeo = null, mineMat = null, boxGeo = null, boxMat = null, oilGeo = null, oilMat = null, shotGeo = null, shotMat = null, shieldGeo = null, shieldMat = null;
function itemAssets() {
  if (boxGeo) return;
  const t = canvasTex(128, 128, (g) => { const gr = g.createLinearGradient(0, 0, 128, 128); gr.addColorStop(0, '#ff2bd0'); gr.addColorStop(0.5, '#ffd23f'); gr.addColorStop(1, '#19e6ff'); g.fillStyle = gr; g.fillRect(0, 0, 128, 128);
    g.fillStyle = '#05040c'; g.fillRect(10, 10, 108, 108); g.fillStyle = '#fff'; g.font = '900 96px Arial, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText('?', 64, 70); });
  boxGeo = new THREE.BoxGeometry(1.5, 1.5, 1.5); boxMat = new THREE.MeshBasicMaterial({ map: t, color: new THREE.Color(1.6, 1.6, 1.6) });
  oilGeo = new THREE.CircleGeometry(2.1, 20).rotateX(-Math.PI / 2); oilMat = new THREE.MeshStandardMaterial({ color: 0x050308, roughness: 0.05, metalness: 1, transparent: true, opacity: 0.92, envMapIntensity: 3 });
  shotGeo = new THREE.ConeGeometry(0.28, 1.5, 8).rotateX(-Math.PI / 2); shotMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(3, 0.5, 0.2) });
  bombGeo = mergeGeometries([new THREE.SphereGeometry(0.5, 14, 10), new THREE.CylinderGeometry(0.08, 0.08, 0.3, 6).translate(0, 0.55, 0)]); bombMat = new THREE.MeshStandardMaterial({ color: 0x15161a, metalness: 0.8, roughness: 0.3, emissive: 0x400800 });
  { const g = new THREE.CylinderGeometry(3.4, 0.5, 9, 16, 8, true), p = g.attributes.position; for (let i = 0; i < p.count; i++) { const y = p.getY(i), a = y * 0.9; p.setXYZ(i, p.getX(i) + Math.sin(a) * 0.5, y + 4.5, p.getZ(i) + Math.cos(a) * 0.5); }
    tornGeo = g; tornMat = new THREE.MeshBasicMaterial({ map: canvasTex(64, 64, (c2) => { c2.fillStyle = 'rgba(190,200,215,0.25)'; c2.fillRect(0, 0, 64, 64); c2.strokeStyle = 'rgba(255,255,255,0.75)'; c2.lineWidth = 3; for (let i = 0; i < 9; i++) { c2.beginPath(); c2.moveTo(0, i * 8 + 2); c2.lineTo(64, i * 8 - 6); c2.stroke(); } }), transparent: true, depthWrite: false, side: THREE.DoubleSide }); }
  droneGeo = mergeGeometries([new THREE.BoxGeometry(0.5, 0.18, 0.5), new THREE.BoxGeometry(1.5, 0.05, 0.12), new THREE.BoxGeometry(0.12, 0.05, 1.5)]); droneMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(0.6, 2.4, 4) });
  mineGeo = new THREE.SphereGeometry(0.42, 12, 8); mineMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(3.2, 0.25, 0.15) });
  shieldGeo = new THREE.SphereGeometry(2.7, 20, 12); shieldMat = new THREE.MeshBasicMaterial({ color: new THREE.Color(0.2, 0.9, 1.6), transparent: true, opacity: 0.22, blending: THREE.AdditiveBlending, depthWrite: false });
}
function spawnBoxes() {
  itemAssets();
  for (const f of [0.1, 0.28, 0.46, 0.64, 0.82]) for (const off of [-8, -4, 0, 4, 8]) {
    const idx = Math.floor(T.N * f); T.point(idx, off, tmp);
    const m = new THREE.Mesh(boxGeo, boxMat); m.userData.shared = true; m.position.set(tmp.x, 1.3, tmp.z); objs.add(m);
    G.boxes.push({ idx, x: tmp.x, z: tmp.z, t: 0, mesh: m });
  }
}
const pick = (w) => { let t = 0; for (const k in w) t += w[k]; let r = Math.random() * t; for (const k in w) { r -= w[k]; if (r <= 0) return k; } return 'turbo'; };
function rollItem(c) {
  const rank = standings().indexOf(c) / Math.max(1, cars.length - 1); // 0 = en tête
  if (rank < 0.2) return pick({ huile: 16, mine: 16, bouclier: 16, fantome: 10, onde: 10, saut: 6, turbo: 12, geant: 6, feu: 14, encre: 4 });
  if (rank > 0.6) return pick({ missile: 10, triple: 12, eclair: 8, nitro: 12, teleport: 10, aimant: 10, geant: 10, gel: 8, turbo: 8, bouclier: 6, drone: 12, mini: 10, bombe: 10, tornade: 8, encre: 8 });
  return pick({ missile: 14, turbo: 12, huile: 8, bouclier: 8, mine: 8, onde: 8, saut: 6, fantome: 7, geant: 7, gel: 6, aimant: 6, triple: 5, nitro: 5, bombe: 10, tornade: 8, feu: 8, drone: 5, mini: 6, encre: 8 });
}
const aheadOf = (c, o) => { const d = ((o.total - c.total) % T.N + T.N) % T.N; return d > 0 && d < T.N * 0.5 ? d * T.ds : -1; };   // distance en mètres si o est devant c
function bolt(o) { for (let k = 0; k < 14; k++) fx.flame(o.x + (Math.random() - 0.5) * 0.8, 0.4 + k * 1.1, o.z + (Math.random() - 0.5) * 0.8, 0, 0, 0, 3.2, 1); fx.burst(o.x, 1, o.z, 1.5, 2.2, 4, 30, 14); }
function useItem(c) {
  const it = c.item; if (!it) return; c.item = null;
  const others = cars.filter(o => o !== c && !o.out);
  if (it === 'turbo') c.turboT = 2.6;
  else if (it === 'nitro') c.nitroT = 4.5;
  else if (it === 'bouclier') c.shieldT = 8;
  else if (it === 'fantome') c.ghostT = 6;
  else if (it === 'geant') c.giantT = 7;
  else if (it === 'aimant') c.magnetT = 4;
  else if (it === 'feu') c.fireT = 5;
  else if (it === 'bombe') {
    const [vx, vz] = velOf(c), m = new THREE.Mesh(bombGeo, bombMat); m.userData.shared = true; objs.add(m);
    G.bombs.push({ x: c.x, y: 1.2 + c.y, z: c.z, vx: vx - Math.sin(c.h) * 34, vz: vz - Math.cos(c.h) * 34, vy: 10, owner: c, mesh: m });
  } else if (it === 'tornade') {
    const m = new THREE.Mesh(tornGeo, tornMat); m.userData.shared = true; m.layers.set(1); objs.add(m);
    G.tornados.push({ s: c.idx + 40 / T.ds, lat: T.lateral(c.x, c.z, c.idx), ph: Math.random() * 6, life: 9, owner: c, arm: 1.5, mesh: m, x: c.x, z: c.z });
  } else if (it === 'drone') {
    // le drone file vers le premier (ou le deuxième si on est en tête) et le foudroie
    const st = standings().filter(o => !o.out), tg = st[0] === c ? st[1] : st[0];
    if (tg) { const m = new THREE.Mesh(droneGeo, droneMat); m.userData.shared = true; objs.add(m); G.shots.push({ s: c.idx + 3, lat: T.lateral(c.x, c.z, c.idx), target: tg, owner: c, life: 14, mesh: m, drone: true }); }
  } else if (it === 'mini') {
    let v = others.filter(o => { const d = aheadOf(c, o); return d > 0 && d < 260; }); if (!v.length) v = others;
    for (const o of v) { if (o.shieldT > 0) { o.shieldT = 0; continue; } o.miniT = 6; fx.burst(o.x, 0.8, o.z, 3, 0.6, 3.2, 22, 8); if (o.isPlayer) flash('Rétréci !'); }
  } else if (it === 'encre') {
    let v = others.filter(o => aheadOf(c, o) > 0); if (!v.length) v = others;
    for (const o of v) { if (o.shieldT > 0) { o.shieldT = 0; continue; } o.inkT = 5.5; if (o.isPlayer) flash('Encre !'); }
  }
  else if (it === 'saut') { c.vy = 12 * RU.saut; c.y = Math.max(c.y, 0.05); }
  else if (it === 'huile' || it === 'mine') {
    const mine = it === 'mine', m = new THREE.Mesh(mine ? mineGeo : oilGeo, mine ? mineMat : oilMat); m.userData.shared = true; const x = c.x + Math.sin(c.h) * 4.5, z = c.z + Math.cos(c.h) * 4.5;
    m.position.set(x, mine ? 0.3 : 0.04, z); m.layers.set(1); m.renderOrder = 3; objs.add(m);
    G.oils.push({ x, z, idx: c.idx, lat: T.lateral(x, z, c.idx), life: mine ? 45 : 30, mesh: m, owner: c, arm: mine ? 1.2 : 0.8, mine });
  } else if (it === 'missile' || it === 'triple') {
    let target = null, bd = 1e9;
    for (const o of others) { const d = aheadOf(c, o); if (d > 0 && d < bd) { bd = d; target = o; } }
    for (const off of (it === 'triple' ? [-3, 0, 3] : [0])) { const m = new THREE.Mesh(shotGeo, shotMat); m.userData.shared = true; objs.add(m);
      G.shots.push({ s: c.idx + 3, lat: T.lateral(c.x, c.z, c.idx) + off, target: off === 0 ? target : null, owner: c, life: 7, mesh: m }); }
  } else if (it === 'eclair') {
    // la foudre frappe tous ceux qui sont devant (ou tout le monde si on est en tête)
    let v = others.filter(o => aheadOf(c, o) > 0); if (!v.length) v = others;
    for (const o of v) { bolt(o); strike(o, false); }
    if (v.some(o => o.isPlayer) || c.isPlayer) audio.thud(1);
  } else if (it === 'gel') {
    let v = others.filter(o => { const d = aheadOf(c, o); return d > 0 && d < 220; }); if (!v.length) v = others.filter(o => Math.hypot(o.x - c.x, o.z - c.z) < 70);
    for (const o of v) { if (o.shieldT > 0) { o.shieldT = 0; continue; } o.iceT = 4.5; fx.burst(o.x, 0.8, o.z, 0.6, 1.6, 3.2, 26, 9); if (o.isPlayer) flash('Verglas !'); }
  } else if (it === 'onde') {
    fx.burst(c.x, 0.7, c.z, 0.5, 1.6, 3.2, 110, 34);
    for (const o of others) { const dx = o.x - c.x, dz = o.z - c.z, d = Math.hypot(dx, dz); if (d > 26 || d < 0.01 || o.ghostT > 0) continue;
      if (o.shieldT > 0) { o.shieldT = 0; continue; }
      const k = 14 * (1 - d / 40), [vx, vz] = velOf(o); setVel(o, vx + dx / d * k, vz + dz / d * k); o.v *= 0.8; o.yawK += (Math.random() < 0.5 ? -1 : 1) * 2; if (o.isPlayer) { o.bump = 1; flash('Onde de choc !'); audio.thud(0.8); } }
    if (c.isPlayer) audio.thud(0.7);
  } else if (it === 'teleport') {
    const lat = clamp(T.lateral(c.x, c.z, c.idx), -(T.limit - 2), T.limit - 2), ni = c.idx + Math.round(75 / T.ds);
    fx.burst(c.x, 1, c.z, 2.4, 0.6, 3.4, 40, 12);
    if (ni >= T.N) { c.lap++; c.idx = ni - T.N; onLap(c); } else c.idx = ni;
    T.point(c.idx, lat, tmp); c.x = tmp.x; c.z = tmp.z; c.h = T.heading(c.idx); c.u = 0; c.total = (c.lap - 1) * T.N + c.idx;
    fx.burst(c.x, 1, c.z, 2.4, 0.6, 3.4, 40, 12); if (c.isPlayer) chaseSnap = true;
  }
  if (c.isPlayer) audio.beep(660, 0.08);
}
function strike(c, strong) {
  if (c.shieldT > 0) { c.shieldT = 0; fx.burst(c.x, 1, c.z, 0.4, 1.6, 3, 24, 12); return; }
  c.spinT = strong ? 1.3 : 1.0; c.v *= 0.55; c.turboT = 0;
  if (strong) { if (player && Math.hypot(c.x - player.x, c.z - player.z) < 90) audio.boom(c.isPlayer ? 1 : 0.5); fx.burst(c.x, 0.8, c.z, 3.5, 1.4, 0.3, 46, 16); for (let i = 0; i < 8; i++) fx.smoke(c.x, 0.8, c.z, 0, 3, 0, 1.6, 0.4, 1.4); }
  if (c.isPlayer) { flash(strong ? 'Touché !' : 'Dérapage !'); c.bump = 0.8; }
}
function stepItems(dt) {
  const N = T.N;
  for (const b of G.boxes) {
    if (b.t > 0) { b.t -= dt; b.mesh.visible = b.t <= 0; continue; }
    b.mesh.rotation.y += dt * 1.6; b.mesh.rotation.x += dt * 0.9; b.mesh.position.y = 1.3 + Math.sin(raceTime * 3 + b.idx) * 0.15;
    for (const c of cars) {
      if (c.out || Math.abs(c.x - b.x) > 2.3 * c.scale || Math.abs(c.z - b.z) > 2.3 * c.scale) continue;
      b.t = 4; b.mesh.visible = false; fx.burst(b.x, 1.3, b.z, 2.5, 1.6, 3, 16, 9);
      if (!c.item) { c.item = rollItem(c); c.ai.itemT = 1 + Math.random() * 4; if (c.isPlayer) audio.beep(990, 0.1); }
      break;
    }
  }
  for (let i = G.shots.length - 1; i >= 0; i--) {
    const s = G.shots[i]; s.life -= dt; s.s += 120 * dt / T.ds;
    if (s.target) s.lat += clamp(T.lateral(s.target.x, s.target.z, s.target.idx) - s.lat, -14 * dt, 14 * dt);
    const i0 = Math.floor(s.s), f = s.s - i0, a = { x: 0, z: 0 }, b = { x: 0, z: 0 };
    T.point(i0, s.lat, a); T.point(i0 + 1, s.lat, b);
    const x = a.x + (b.x - a.x) * f, z = a.z + (b.z - a.z) * f;
    s.mesh.position.set(x, s.drone ? 4.5 : 0.9, z); s.mesh.rotation.y = s.drone ? raceTime * 9 : T.heading(i0);
    if (s.drone) { s.s += 60 * dt / T.ds; if (s.target && !s.target.out && Math.abs(s.target.x - x) < 5 && Math.abs(s.target.z - z) < 5) { bolt(s.target); strike(s.target, true); objs.remove(s.mesh); G.shots.splice(i, 1); } else if (s.life <= 0 || !s.target || s.target.out) { objs.remove(s.mesh); G.shots.splice(i, 1); } continue; }
    fx.flame(x, 0.9, z, 0, 0, 0, 1.2); if (Math.random() < 0.5) fx.smoke(x, 0.9, z, 0, 0.5, 0, 0.7, 0.25, 0.7);
    let done = s.life <= 0;
    for (const c of cars) { if (c === s.owner || c.out || c.ghostT > 0) continue; if (Math.abs(c.x - x) < 3 && Math.abs(c.z - z) < 3 && c.y < 2.5) { strike(c, true); done = true; break; } }
    if (done) { objs.remove(s.mesh); G.shots.splice(i, 1); }
  }
  for (let i = G.oils.length - 1; i >= 0; i--) {
    const o = G.oils[i]; o.life -= dt; o.arm -= dt;
    let done = o.life <= 0;
    if (o.mine) o.mesh.scale.setScalar(1 + 0.25 * Math.sin(raceTime * 9));
    for (const c of cars) { if ((c === o.owner && o.arm > 0) || c.out || c.ghostT > 0 || c.y > 1) continue; if (Math.abs(c.x - o.x) < 2.3 && Math.abs(c.z - o.z) < 2.3 && c.spinT <= 0) { strike(c, !!o.mine); if (o.mine) { fx.burst(o.x, 0.6, o.z, 3.6, 1.2, 0.2, 70, 20); if (c.isPlayer) audio.thud(1); } done = true; break; } }
    if (done) { if (o.mesh) objs.remove(o.mesh); G.oils.splice(i, 1); }
  }
  for (const c of cars) {
    if (c.shieldT > 0 && !c.vis.shield) { c.vis.shield = new THREE.Mesh(shieldGeo, shieldMat); c.vis.shield.userData.shared = true; c.vis.shield.position.y = 0.8; c.vis.shield.layers.set(1); c.vis.root.add(c.vis.shield); }
    if (c.vis.shield) c.vis.shield.visible = c.shieldT > 0;
  }
  // bombes : lancées en cloche, elles explosent à l'impact et soufflent tout dans un rayon de 9 m
  for (let i = G.bombs.length - 1; i >= 0; i--) { const b = G.bombs[i]; b.vy -= 22 * RU.gravite * dt; b.x += b.vx * dt; b.y += b.vy * dt; b.z += b.vz * dt; b.mesh.position.set(b.x, b.y, b.z); b.mesh.rotation.x += dt * 8;
    if (Math.random() < 0.6) fx.ember(b.x, b.y + 0.6, b.z, 0, 1, 0);
    if (b.y <= 0.3) { fx.burst(b.x, 0.8, b.z, 4, 1.6, 0.3, 120, 26); for (let k = 0; k < 14; k++) fx.smoke(b.x + (Math.random() - 0.5) * 5, 0.8, b.z + (Math.random() - 0.5) * 5, 0, 4, 0, 2.6, 0.45, 1.8);
      if (player && Math.hypot(b.x - player.x, b.z - player.z) < 120) audio.boom(1);
      for (const c of cars) { if (c.out || c.ghostT > 0) continue; const d = Math.hypot(c.x - b.x, c.z - b.z); if (d < 9 && (c !== b.owner || d < 4)) { strike(c, true); c.vy = Math.max(c.vy, 7); c.y = Math.max(c.y, 0.05); } }
      objs.remove(b.mesh); G.bombs.splice(i, 1); } }
  // tornades : elles remontent la piste en zigzaguant et soulèvent les voitures
  for (let i = G.tornados.length - 1; i >= 0; i--) { const o = G.tornados[i]; o.life -= dt; o.arm -= dt; o.s += 24 * dt / T.ds; o.ph += dt;
    T.point(Math.floor(o.s), clamp(o.lat + Math.sin(o.ph * 1.3) * 7, -(T.limit - 2), T.limit - 2), tmp); o.x = tmp.x; o.z = tmp.z; o.mesh.position.set(o.x, 0, o.z); o.mesh.rotation.y -= dt * 9; tornMat.map.offset.y = raceTime * 0.6;
    for (let k = 0; k < 2; k++) { const a = Math.random() * 6.28, r = 1 + Math.random() * 3; fx.dust(o.x + Math.cos(a) * r, Math.random() * 6, o.z + Math.sin(a) * r, -Math.sin(a) * 9, 2, Math.cos(a) * 9, 1.6); }
    for (const c of cars) { if (c.out || c.ghostT > 0 || (c === o.owner && o.arm > 0) || c.spinT > 0) continue; if (Math.hypot(c.x - o.x, c.z - o.z) < 4.2 * c.scale) { if (c.shieldT > 0) { c.shieldT = 0; continue; } c.spinT = 1.4; c.vy = 11; c.y = Math.max(c.y, 0.05); c.v *= 0.6; if (c.isPlayer) { flash('Emporté par la tornade !'); c.bump = 1; audio.thud(0.8); } } }
    if (o.life <= 0) { objs.remove(o.mesh); G.tornados.splice(i, 1); } }
  // traînée de feu : la voiture sème des flammes qui brûlent ceux qui roulent dessus
  for (const c of cars) { if (!(c.fireT > 0) || c.out) continue; c.fireD -= Math.abs(c.v) * dt; if (c.fireD <= 0) { c.fireD = 3.2; G.oils.push({ x: c.x + Math.sin(c.h) * 3, z: c.z + Math.cos(c.h) * 3, idx: c.idx, lat: T.lateral(c.x, c.z, c.idx), life: 4.5, mesh: null, owner: c, arm: 1.2, fire: true }); } }
  for (const o of G.oils) if (o.fire) { fx.flame(o.x + (Math.random() - 0.5) * 2, 0.3, o.z + (Math.random() - 0.5) * 2, 0, 3.5, 0, 2.2); if (Math.random() < 0.15) fx.smoke(o.x, 1, o.z, 0, 2, 0, 1.2, 0.2, 1); }
  // aimant : accroché à la voiture de devant, on est tiré vers elle pendant qu'elle est retenue
  for (const c of cars) { if (!(c.magnetT > 0)) continue; let tg = null, bd = 110;
    for (const o of cars) { if (o === c || o.out) continue; const d = aheadOf(c, o); if (d > 0 && d < bd) { bd = d; tg = o; } }
    if (tg) { c.turboT = Math.max(c.turboT, 0.15); if (tg.v > 12) tg.v -= 7 * dt; const k = Math.random(); fx.flame(c.x + (tg.x - c.x) * k, 0.8, c.z + (tg.z - c.z) * k, 0, 0, 0, 1.4, 1); } }
  void N;
}

// ---------- obstacles : cônes et barrières qui s'envolent, caisses qui éclatent, piles de pneus, blocs de béton, tremplins, zones turbo ----------
const OB = { cone: { r: 0.42, leger: true }, barriere: { r: 0.9, leger: true }, caisse: { r: 0.8, casse: true }, pneus: { r: 0.85, e: 0.6 }, bloc: { r: 1.05, e: 0.12 }, tremplin: { zone: true }, turbo: { zone: true } };
let OA = null;
function obstacleAssets() {
  if (OA) return OA;
  const std = (map, o = {}) => new THREE.MeshStandardMaterial(Object.assign({ map, roughness: 0.75, metalness: 0.05 }, o));
  const geo = (g) => { g.userData.keep = true; return g; };
  OA = {};
  OA.cone = [geo(mergeGeometries([new THREE.ConeGeometry(0.3, 0.78, 14, 1, true).translate(0, 0.42, 0), new THREE.BoxGeometry(0.66, 0.05, 0.66).translate(0, 0.025, 0)])),
    std(canvasTex(8, 64, (g) => { g.fillStyle = '#ff5a10'; g.fillRect(0, 0, 8, 64); g.fillStyle = '#fff'; g.fillRect(0, 18, 8, 12); g.fillRect(0, 38, 8, 6); }), { emissive: 0x401000 })];
  OA.barriere = [geo(new THREE.BoxGeometry(2.0, 0.85, 0.42).translate(0, 0.43, 0)), std(canvasTex(128, 32, (g) => { for (let i = 0; i < 8; i++) { g.fillStyle = i % 2 ? '#f4f4f4' : '#d8121e'; g.fillRect(i * 16, 0, 16, 32); } }))];
  OA.caisse = [geo(new THREE.BoxGeometry(1.3, 1.3, 1.3).translate(0, 0.65, 0)), std(canvasTex(64, 64, (g) => { g.fillStyle = '#9a6a38'; g.fillRect(0, 0, 64, 64); g.strokeStyle = '#5a3a1c'; g.lineWidth = 3; for (let i = 0; i <= 4; i++) { g.beginPath(); g.moveTo(0, i * 16); g.lineTo(64, i * 16); g.stroke(); } g.lineWidth = 6; g.strokeRect(3, 3, 58, 58); g.beginPath(); g.moveTo(4, 4); g.lineTo(60, 60); g.stroke(); }))];
  OA.pneus = [geo(mergeGeometries([0.22, 0.64, 1.06].map(y => new THREE.TorusGeometry(0.52, 0.22, 8, 18).rotateX(Math.PI / 2).translate(0, y, 0)))), new THREE.MeshStandardMaterial({ color: 0x141418, roughness: 0.9 })];
  OA.bloc = [geo(new THREE.BoxGeometry(2.2, 0.9, 0.7).translate(0, 0.45, 0)), std(canvasTex(128, 64, (g) => { g.fillStyle = '#9a9aa0'; g.fillRect(0, 0, 128, 64); g.fillStyle = '#ffd23f'; g.fillRect(0, 8, 128, 22); g.fillStyle = '#15151a'; for (let i = -1; i < 9; i++) { g.beginPath(); g.moveTo(i * 20, 30); g.lineTo(i * 20 + 10, 30); g.lineTo(i * 20 + 22, 8); g.lineTo(i * 20 + 12, 8); g.fill(); } }))];
  const arrows = (bg, fg) => canvasTex(64, 128, (g) => { g.fillStyle = bg; g.fillRect(0, 0, 64, 128); g.strokeStyle = fg; g.lineWidth = 9; for (let i = 0; i < 4; i++) { const y = 28 + i * 32; g.beginPath(); g.moveTo(10, y); g.lineTo(32, y - 20); g.lineTo(54, y); g.stroke(); } });
  // tremplin : un plan incliné (l'avant du véhicule arrive par +z et monte vers -z)
  { const w = 2.6, l = 3.2, h = 1.5, P = [-w, 0, l, w, 0, l, -w, h, -l, w, h, -l,  -w, 0, -l, w, 0, -l], g = new THREE.BufferGeometry();
    g.setAttribute('position', new THREE.Float32BufferAttribute(P, 3)); g.setAttribute('uv', new THREE.Float32BufferAttribute([0, 0, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0], 2));
    g.setIndex([0, 1, 2, 1, 3, 2, 0, 2, 4, 1, 5, 3, 2, 3, 4, 3, 5, 4]); g.computeVertexNormals();
    OA.tremplin = [geo(g), new THREE.MeshStandardMaterial({ map: arrows('#141624', '#ffd23f'), roughness: 0.5, metalness: 0.3, emissive: 0x332a08, side: THREE.DoubleSide })]; }
  OA.turboTex = arrows('rgba(0,0,0,0)', '#19e6ff'); OA.turboTex.wrapT = THREE.RepeatWrapping;
  OA.turbo = [geo(new THREE.PlaneGeometry(5, 9).rotateX(-Math.PI / 2)), new THREE.MeshBasicMaterial({ map: OA.turboTex, color: new THREE.Color(1.8, 1.8, 1.8), transparent: true, blending: THREE.AdditiveBlending, depthWrite: false })];
  return OA;
}
// nombre d'obstacles selon le réglage « Aucun / Parfois / Souvent / Chaos » et la longueur du circuit
function obstaclePreset(level, L) { const k = [0, 1 / 260, 1 / 100, 1 / 35][level] || 0, z = [0, 1 / 1500, 1 / 700, 1 / 300][level] || 0; return { obstacles: Math.round(L * k), tremplins: Math.round(L * z), turbos: Math.round(L * z), trafic: 0 }; }
function spawnObstacles(n, nRamps, nTurbos) {
  const A = obstacleAssets(), N = T.N, latMax = (T.libre ? T.half : T.limit) - 1.4, i0 = Math.ceil(50 / T.ds), i1 = N - Math.ceil(140 / T.ds);
  if (i1 <= i0) return;
  const place = (type, idx, lat) => {
    idx = ((Math.round(idx) % N) + N) % N; if (idx < i0 || idx > i1) return;
    lat = clamp(lat, -latMax, latMax); T.point(idx, lat, tmp);
    const m = new THREE.Mesh(A[type][0], A[type][1]); m.userData.shared = true; const h = T.heading(idx);
    m.position.set(tmp.x, type === 'turbo' ? 0.035 : 0, tmp.z); m.rotation.y = h; if (type === 'turbo') { m.layers.set(1); m.renderOrder = 3; }
    objs.add(m);
    G.obst.push({ type, def: OB[type], idx, lat, x: tmp.x, z: tmp.z, y: 0, h, mesh: m, state: 0, t: 0, vx: 0, vy: 0, vz: 0, hx: tmp.x, hz: tmp.z });
  };
  const rIdx = () => i0 + Math.random() * (i1 - i0), rLat = (m = 0) => (Math.random() * 2 - 1) * Math.max(0, latMax - m);
  const kinds = ['cone', 'cone', 'barriere', 'caisse', 'caisse', 'pneus', 'bloc'];
  for (let i = 0; i < n; i++) {
    const type = kinds[Math.floor(Math.random() * kinds.length)], idx = rIdx(), lat = rLat();
    if (type === 'cone' && Math.random() < 0.6) { const dir = Math.random() < 0.5 ? -1 : 1, m = Math.min(5, n - i); for (let k = 0; k < m; k++) place('cone', idx + k * 3.5 / T.ds, lat + dir * k * 1.5); i += m - 1; }   // rangée de cônes en biais
    else place(type, idx, lat);
  }
  for (let i = 0; i < nRamps; i++) place('tremplin', rIdx(), rLat(2.2));
  for (let i = 0; i < nTurbos; i++) place('turbo', rIdx(), rLat(2.2));
}
function stepObstacles(dt) {
  const N = T.N;
  if (OA) OA.turboTex.offset.y = (raceTime * 1.6) % 1;
  for (const o of G.obst) {
    if (o.state === 1) {                                           // en vol après un choc
      o.vy -= 22 * RU.gravite * dt; o.x += o.vx * dt; o.y += o.vy * dt; o.z += o.vz * dt;
      o.mesh.rotation.x += o.vx * 0.25 * dt + 4 * dt; o.mesh.rotation.z += o.vz * 0.25 * dt;
      if (o.y <= 0) { o.y = 0; if (Math.abs(o.vy) < 3) { o.state = 2; o.t = 10; o.mesh.rotation.set(Math.PI / 2, o.mesh.rotation.y, 0); } else { o.vy = -o.vy * 0.4; o.vx *= 0.6; o.vz *= 0.6; } }
      o.mesh.position.set(o.x, o.y + (o.state === 2 ? 0.3 : 0), o.z);
    } else if (o.state === 2) { o.t -= dt; if (o.t <= 0) { o.state = 0; o.x = o.hx; o.z = o.hz; o.y = 0; o.mesh.visible = true; o.mesh.position.set(o.x, 0, o.z); o.mesh.rotation.set(0, o.h, 0); } }
  }
  for (const c of cars) {
    if (c.out) continue;
    const D = discs(c), sh = Math.sin(c.h), ch = Math.cos(c.h), sp = Math.abs(c.v);
    for (const o of G.obst) {
      if (o.state) continue;
      let di = o.idx - c.idx; if (di > N / 2) di -= N; else if (di < -N / 2) di += N;
      if (di > 8 || di < -8) continue;
      const dx = c.x - o.x, dz = c.z - o.z;
      if (o.def.zone) {
        const f = -Math.sin(o.h) * dx - Math.cos(o.h) * dz, l = Math.cos(o.h) * dx - Math.sin(o.h) * dz;   // position dans le repère de la zone
        if (o.type === 'tremplin') { if (Math.abs(l) < 2.6 + D.r * 0.5 && Math.abs(f) < 3 && c.y < 0.4 && c.vy <= 0 && c.v > 5 && Math.cos(c.h - o.h) > 0.3) { c.vy = clamp(sp * 0.13, 4, 8.5) * RU.saut; c.y = 0.4; if (c.isPlayer) audio.beep(520, 0.08); } }
        else if (Math.abs(l) < 2.5 + D.r * 0.5 && Math.abs(f) < 4.5 && c.y < 0.4) { if (c.turboT < 0.5 && c.isPlayer) audio.beep(1040, 0.06); c.turboT = Math.max(c.turboT, 1.6); }
        continue;
      }
      if (c.ghostT > 0 || c.y > 1.3) continue;
      let pen = 0, nx = 0, nz = 0;
      for (const fo of D.offs) { const ex = o.x - (c.x - sh * fo), ez = o.z - (c.z - ch * fo), d = Math.hypot(ex, ez), q = D.r + o.def.r - d; if (q > pen && d > 1e-4) { pen = q; nx = ex / d; nz = ez / d; } }
      if (!pen) continue;
      let [vx, vz] = velOf(c); const vn = vx * nx + vz * nz;
      if (o.def.casse) {                                           // caisse en bois : elle éclate
        o.state = 2; o.t = 14; o.mesh.visible = false; fx.burst(o.x, 0.7, o.z, 1.6, 0.9, 0.35, 34, 12); for (let k = 0; k < 4; k++) fx.smoke(o.x, 0.6, o.z, vx * 0.3, 2, vz * 0.3, 1.4, 0.3, 1);
        c.v *= 0.84; if (c.isPlayer) { c.bump = Math.max(c.bump || 0, 0.6); audio.thud(0.5); }
      } else if (o.def.leger || c.giantT > 0) {                    // cône, barrière : projeté par le choc
        o.state = 1; o.vx = vx * 1.1 + nx * 4; o.vz = vz * 1.1 + nz * 4; o.vy = 4 + Math.min(14, sp * 0.14); o.y = 0.2;
        c.v *= o.type === 'cone' ? 0.985 : 0.93; if (c.isPlayer) { c.bump = Math.max(c.bump || 0, 0.25); audio.thud(o.type === 'cone' ? 0.2 : 0.4); }
      } else {                                                     // pneus, béton : obstacle fixe
        c.x -= nx * pen; c.z -= nz * pen;
        if (vn > 0) {
          const e = o.def.e; vx -= (1 + e) * vn * nx; vz -= (1 + e) * vn * nz; setVel(c, vx, vz); if (e < 0.3) c.v *= 0.8;
          c.yawK = clamp(c.yawK + (nx * ch - nz * sh) * Math.min(2.4, vn * 0.12), -3, 3);
          const n = Math.min(16, vn); for (let k = 0; k < n; k++) fx.spark(o.x - nx * o.def.r, 0.5, o.z - nz * o.def.r, vx * 0.3, 2, vz * 0.3);
          if (c.isPlayer) { c.bump = Math.max(c.bump || 0, Math.min(1.2, vn / 12)); audio.thud(vn / 18); }
        }
      }
    }
  }
}


// ---------- flaques d'eau : gerbes à la traversée, freinage par l'eau, aquaplanage à haute vitesse ----------
let pudGeo = null, pudMat = null;
function spawnPuddles() {
  const th = world.theme; if (!th || !T) return;
  if (th.rain === 'neige' || (th.sol && th.sol.kind === 2)) return;
  const k = th.orage ? 1 / 70 : th.rain === true ? 1 / 170 : (th.wet ?? 1) >= 0.8 ? 1 / 320 : 0, n = Math.min(70, Math.round(T.L * k));
  const gues = th.mer && !T.libre ? [0.22, 0.5, 0.78] : [];   // bord de mer : la marée recouvre la piste en trois endroits
  if (!n && !gues.length) return;
  if (!pudGeo) { pudGeo = new THREE.PlaneGeometry(2, 2).rotateX(-Math.PI / 2); pudGeo.userData.keep = true;
    pudMat = new THREE.ShaderMaterial({ transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -1,
      uniforms: { time: { value: 0 }, sky: { value: new THREE.Color() }, fogColor: { value: new THREE.Color() }, fogDensity: { value: 0 }, pluie: { value: 0 } },
      vertexShader: 'varying vec2 vU; varying vec3 vW; void main(){ vU = uv*2.0 - 1.0; vec4 w = modelMatrix*vec4(position,1.); vW = w.xyz; gl_Position = projectionMatrix*viewMatrix*w; }',
      fragmentShader: `uniform float time; uniform vec3 sky; uniform vec3 fogColor; uniform float fogDensity; uniform float pluie; varying vec2 vU; varying vec3 vW;
        float h(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
        float n(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f); return mix(mix(h(i),h(i+vec2(1,0)),f.x), mix(h(i+vec2(0,1)),h(i+vec2(1,1)),f.x), f.y); }
        void main(){ float r = length(vU);
          float edge = r + (n(vW.xz*0.55) - 0.5)*0.5 + (n(vW.xz*1.9) - 0.5)*0.16;                    // contour irrégulier
          float a = smoothstep(0.94, 0.66, edge); if (a < 0.01) discard;
          vec3 toCam = cameraPosition - vW; float dist = length(toCam); vec3 V = toCam/dist;
          float rip = 0.0;                                                                            // ronds dans l'eau sous la pluie
          if (pluie > 0.0) { vec2 g = vW.xz*1.5; vec2 id = floor(g); vec2 f = fract(g) - 0.5; float t = fract(time*1.4 + h(id)*7.0); float d = length(f - (vec2(h(id+3.1), h(id+7.7)) - 0.5)*0.5);
            rip = smoothstep(0.04, 0.0, abs(d - t*0.4)) * (1.0 - t) * pluie; }
          float fres = 0.1 + 0.9*pow(1.0 - max(V.y, 0.0), 4.0);
          vec3 col = mix(vec3(0.010, 0.014, 0.020), sky, fres) + sky*rip*0.8 + vec3(rip)*0.12;
          col = mix(col, fogColor, 1.0 - exp(-fogDensity*fogDensity*dist*dist));
          gl_FragColor = vec4(col, a*(0.55 + 0.4*fres));
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }` }); }
  const u = pudMat.uniforms, city = th.env !== 'nature';
  u.sky.value.fromArray(th.sky[city ? 2 : 1]); if (city) u.sky.value.lerp(new THREE.Color(th.a), 0.35).multiplyScalar(0.9);
  u.fogColor.value.set(th.fog); u.fogDensity.value = th.dens; u.pluie.value = th.rain === true ? (th.orage ? 1 : 0.6) : 0;
  const N = T.N, i0 = Math.ceil(60 / T.ds), i1 = N - Math.ceil(120 / T.ds), latMax = (T.libre ? T.half : T.limit) - 1.2;
  if (i1 <= i0) return;
  for (let q = 0; q < n; q++) {
    const idx = Math.floor(i0 + Math.random() * (i1 - i0)), rx = Math.min(1.4 + Math.random() * 1.9, Math.max(1, latMax * 0.6)), rz = 2.6 + Math.random() * 4.2, lat = (Math.random() * 2 - 1) * Math.max(0, latMax - rx * 0.6);
    T.point(idx, lat, tmp); const h = T.heading(idx);
    const m = new THREE.Mesh(pudGeo, pudMat); m.userData.shared = true; m.position.set(tmp.x, 0.03, tmp.z); m.rotation.y = h; m.scale.set(rx, 1, rz); m.layers.set(1); m.renderOrder = 3; objs.add(m);
    G.puddles.push({ x: tmp.x, z: tmp.z, idx, h, rx, rz, mesh: m });
  }
  // gués : nappe d'eau sur toute la largeur, plus profonde, qui freine nettement
  for (const f of gues) { const idx = Math.floor(N * f), rx = T.half + 0.4, rz = 9; T.point(idx, 0, tmp); const h = T.heading(idx);
    const m = new THREE.Mesh(pudGeo, pudMat); m.userData.shared = true; m.position.set(tmp.x, 0.03, tmp.z); m.rotation.y = h; m.scale.set(rx * 1.25, 1, rz * 1.2); m.layers.set(1); m.renderOrder = 3; objs.add(m);
    G.puddles.push({ x: tmp.x, z: tmp.z, idx, h, rx, rz, mesh: m, gue: true }); }
}
function stepPuddles(dt) {
  const N = T.N;
  for (const c of cars) {
    if (c.out || c.y > 0.05 || c.fly) { c.pud = null; continue; }
    let inP = null;
    for (const p of G.puddles) {
      let di = p.idx - c.idx; if (di > N / 2) di -= N; else if (di < -N / 2) di += N;
      if (di > 8 || di < -8) continue;
      const dx = c.x - p.x, dz = c.z - p.z, f = -Math.sin(p.h) * dx - Math.cos(p.h) * dz, l = Math.cos(p.h) * dx - Math.sin(p.h) * dz;
      if ((f / (p.rz + 1.3)) ** 2 + (l / (p.rx + c.vis.half * 0.7)) ** 2 < 1) { inP = p; break; }
    }
    const sp = Math.abs(c.v);
    if (inP && sp > 4) {
      if (c.pud !== inP) {                                         // entrée dans la flaque : deux murs d'eau
        const pw = clamp(sp / 42, 0.3, 1.5) * (inP.gue ? 1.35 : 1), [vx, vz] = velOf(c);
        fx.plouf(c.x - Math.sin(c.h) * c.vis.len * 0.55, c.z - Math.cos(c.h) * c.vis.len * 0.55, vx, vz, pw, c.vis.half);
        if (c.isPlayer) { audio.splash(pw); G.lens = Math.max(G.lens, 0.45 + 0.4 * pw); c.bump = Math.max(c.bump || 0, 0.12 * pw); }
        else if (player && Math.hypot(c.x - player.x, c.z - player.z) < 45) audio.splash(pw * 0.35);
      }
      if (sp > 10) c.v *= Math.exp(-(inP.gue ? 0.75 : 0.4) * dt);  // l'eau freine, un gué davantage
      if (sp > 37) c.aquaT = 0.22;                                 // trop vite : les pneus flottent
      c.pud = inP;
    } else c.pud = null;
  }
}

// ---------- herbe et blé couchés par les véhicules ----------
let trailLast = null;
function stepBend(dt) {
  const B = world && world.bend; if (!B) return;
  const P = B.push; let n = 0;
  if (T && T.libre) for (const c of cars) {
    if (c.out || !c.offroad || c.y > 0.7 || n + 2 > P.length) continue;
    const sh = Math.sin(c.h), ch = Math.cos(c.h), r = c.vis.half * c.scale + 0.95, k = clamp(1 - c.y / 0.7, 0, 1);
    for (const f of [-0.5, 0.5]) P[n++].set(c.x + sh * c.vis.len * f, c.z + ch * c.vis.len * f, r, k);
  }
  for (let i = n; i < P.length; i++) P[i].w = 0;
  const p = player;
  if (p && p.offroad && p.y < 0.3 && T && T.libre && mode === 'race') {
    if (!trailLast || Math.hypot(p.x - trailLast.x0, p.z - trailLast.z0) > 1.1) { const [vx, vz] = velOf(p), l = Math.hypot(vx, vz);
      if (l > 0.5) { trailLast = { x0: p.x, z0: p.z, x: p.x + Math.sin(p.h) * p.vis.len * 0.5, z: p.z + Math.cos(p.h) * p.vis.len * 0.5, dx: vx / l, dz: vz / l, s: 1 }; trail.push(trailLast); if (trail.length > B.trail.length) trail.shift(); } }
  } else trailLast = null;
  if (mode !== 'pause') for (let i = trail.length - 1; i >= 0; i--) { trail[i].s -= dt / 22; if (trail[i].s <= 0) trail.splice(i, 1); }   // le blé se relève très lentement
  for (let i = 0; i < B.trail.length; i++) { const t = trail[i]; if (t) B.trail[i].set(t.x, t.z, t.dx * t.s, t.dz * t.s); else B.trail[i].set(0, 0, 0, 0); }
  B.focus.set(camera.position.x, camera.position.z, n > 0 || trail.length ? 1 : 0);
}

// ---------- balade libre : circulation ----------
// monde ouvert : pilotes en voitures de course qui sillonnent la vallée à bonne allure (on peut se mesurer à eux)
const PILOTES = ['Kaïto', 'Luna', 'Rex', 'Mila', 'Zéphyr', 'Nova', 'Axel', 'Iris', 'Oslo', 'Vega', 'Niko', 'Jade', 'Soren', 'Lila'];
function spawnRacers(n) {
  const pool = CARS.map((d, i) => i).filter(i => i !== selCar && !CARS[i].vol);
  for (let k = 0; k < n; k++) {
    const def = CARS[pool[(k * 5 + 3) % pool.length]], c = makeCarEntity(def, PAINTS[(k * 7 + 2) % PAINTS.length], false, PILOTES[k % PILOTES.length], DIFFS[k % 3 === 0 ? 3 : 2]);
    const i = Math.round((k + 0.6) * T.N / n + 40) % T.N; T.point(i, 2.3, tmp);
    Object.assign(c, { x: tmp.x, z: tmp.z, h: T.heading(i), idx: i, total: i, v: 20 }); c.ai.free = true; c.ai.pass = 0; c.ai.base = c.ai.off = 2.3;
  }
}
// voitures exposées sur les podiums du festival (elles tournent lentement)
function showcase(fest) {
  G.show = [];
  if (!fest || !fest.podiums) return;
  fest.podiums.forEach((p, k) => { const def = CARS[(selCar + 2 + k * 3) % CARS.length], vis = createCar(def, PAINTS[(k * 3 + 5) % PAINTS.length]);
    if (vis.beam) vis.beam.visible = false; vis.root.position.set(p[0], p[1], p[2]); vis.root.rotation.y = k * 1.3; objs.add(vis.root); if (Q.shadow) shadowize(vis.root, true); G.show.push({ vis, sp: 0.25 + 0.08 * k }); });
}
function spawnTraffic(n, sensUnique) {
  for (let i = 0; i < n; i++) {
    const def = TRAFIC[i % TRAFIC.length], vis = createCar(def, TRAFIC_PAINTS[(i * 3 + 1) % TRAFIC_PAINTS.length]);
    if (vis.beam) vis.beam.visible = false; vis.wet = world.theme.wet ?? 1; vis.root.rotation.order = 'YXZ';
    scene.add(vis.root);
    const dir = sensUnique ? 1 : i % 2 ? -1 : 1, lat = sensUnique ? (Math.random() * 2 - 1) * Math.max(0, T.limit - 2.5) : dir * 2.3;
    G.traffic.push({ vis, s: 60 + (i + 0.5) * (T.N - 80) / n, dir, lat, speed: 19 + (i * 37 % 9), cur: 20, stun: 0, x: 0, z: 0, h: 0, y: 0, v: 20, u: 0, yawK: 0, mass: 5, rail: true });
  }
}
function stepTraffic(dt) {
  const N = T.N, a = { x: 0, z: 0 }, b = { x: 0, z: 0 };
  for (const t of G.traffic) {
    let want = t.speed;
    if (t.stun > 0) { t.stun -= dt; want = 0; }
    const sh = Math.sin(t.h), ch = Math.cos(t.h);
    const ahead = o => {
      const dx = o.x-t.x, dz = o.z-t.z;
      const gap = -sh*dx-ch*dz;
      if (gap <= 0 || gap > 65 || Math.abs(ch*dx-sh*dz) > 2.2) return;
      const leader = Math.max(0, o.v*Math.cos(o.h-t.h));
      // Distance de sécurité, puis freinage plus ferme en cas de rapprochement.
      const clear = Math.max(0, gap-t.vis.len-o.vis.len-1.6);
      want = Math.min(want, Math.sqrt(leader*leader+10*clear), clear/1.15);
    };
    for (const o of cars) if (!o.out && !(o.ghostT > 0) && o.y < 1.6) ahead(o);
    for (const o of G.traffic) if (o !== t && o.dir === t.dir) ahead(o);
    const bend = Math.abs(T.k[Math.floor(t.s + t.dir*t.cur/T.ds + N)%N]);
    want = Math.min(want, Math.sqrt(5/Math.max(0.001,bend)));
    const prev = t.cur;
    t.cur += clamp(want-t.cur, (want < t.cur-8 ? -12 : -5)*dt, 3.5*dt);
    t.s = (t.s + t.dir * t.cur * dt / T.ds + N) % N;
    const i0 = Math.floor(t.s), f = t.s - i0;
    T.point(i0, t.lat, a); T.point(i0 + 1, t.lat, b);
    t.x = a.x + (b.x - a.x) * f; t.z = a.z + (b.z - a.z) * f;
    const h0 = T.heading(i0);
    t.h = wrap(h0 + wrap(T.heading(i0+1)-h0)*f + (t.dir < 0 ? Math.PI : 0));
    t.v = t.cur;
    const turn = -wrap(T.heading(i0+1)-h0)*t.dir/T.ds;
    t.vis.root.position.set(t.x, groundAt(t.x,t.z,i0), t.z);
    t.vis.root.rotation.y = t.h;
    t.steer = (t.steer || 0) + (clamp(Math.atan(2.65*turn)/0.42,-1,1)-(t.steer || 0))*(1-Math.exp(-9*dt));
    animateCar(t.vis, dt, t.cur, t.steer, turn*t.cur*t.cur, (t.cur-prev)/Math.max(dt,1e-6), want < t.cur-0.5, time);
  }
}

// ---------- foot en voiture ----------
function kickoff() {
  const A = ARENA;
  Object.assign(ball, { x: 0, y: A.ballR + 0.5, z: 0, vx: 0, vy: 0, vz: 0 });
  const slots = [[0, 30], [-15, 44], [15, 50]];
  const count = [0, 0];
  for (const c of cars) {
    const s = slots[count[c.team]++ % 3], sg = c.team === 0 ? 1 : -1;
    Object.assign(c, { x: s[0] * sg, z: s[1] * sg, h: c.team === 0 ? 0 : Math.PI, v: 0, u: 0, y: 0, vy: 0, pitch: 0, jumps: 0, steer: 0, boost: 34, spinT: 0 });
  }
  for (const p of world.pads) { p.t = 0; p.mesh.visible = true; }
  chaseSnap = true;
}
function stepBall(dt) {
  const A = ARENA, r = A.ballR, b = ball;
  b.vy -= 20 * dt;
  b.x += b.vx * dt; b.y += b.vy * dt; b.z += b.vz * dt;
  const k = Math.exp(-0.28 * dt); b.vx *= k; b.vz *= k;
  if (b.y < r) { b.y = r; if (b.vy < 0) b.vy = -b.vy * 0.62; if (Math.abs(b.vy) < 1.3) b.vy = 0; const f = Math.exp(-0.45 * dt); b.vx *= f; b.vz *= f; }
  if (b.y > A.ceil - r) { b.y = A.ceil - r; b.vy = -Math.abs(b.vy) * 0.7; }
  if (Math.abs(b.x) > A.hx - r) { b.x = Math.sign(b.x) * (A.hx - r); b.vx = -b.vx * 0.75; }
  if (Math.abs(b.z) > A.hz - r) {
    const open = Math.abs(b.x) < A.goalW - r * 0.5 && b.y < A.goalH - r * 0.4;
    if (!open) { b.z = Math.sign(b.z) * (A.hz - r); b.vz = -b.vz * 0.75; }
    else if (Math.abs(b.z) > A.hz + r * 0.5) return b.z < 0 ? 0 : 1; // les bleus (0) marquent du côté -z
  }
  for (const c of cars) {
    const cy = c.y + 0.75, dx = b.x - c.x, dy = b.y - cy, dz = b.z - c.z, d = Math.hypot(dx, dy, dz), R = r + 1.75;
    if (d >= R || d < 1e-3) continue;
    let nx = dx / d, ny = dy / d + 0.22, nz = dz / d; const nl = Math.hypot(nx, ny, nz); nx /= nl; ny /= nl; nz /= nl;
    const sh = Math.sin(c.h), ch = Math.cos(c.h), cvx = -sh * c.v + ch * c.u, cvz = -ch * c.v - sh * c.u;
    const rel = (b.vx - cvx) * nx + (b.vy - c.vy) * ny + (b.vz - cvz) * nz;
    b.x = c.x + (dx / d) * R; b.y = Math.max(r, cy + (dy / d) * R); b.z = c.z + (dz / d) * R;
    if (rel < 0) {
      const j = -1.2 * rel; b.vx += nx * j; b.vy += ny * j; b.vz += nz * j;
      b.last = c; c.v *= 0.9;
      if (j > 12) { for (let i = 0; i < 6; i++) fx.spark(b.x - nx * r, b.y - ny * r, b.z - nz * r, 0, 2, 0); }
    }
  }
  const sp = Math.hypot(b.vx, b.vy, b.vz); if (sp > 62) { const s = 62 / sp; b.vx *= s; b.vy *= s; b.vz *= s; }
  return -1;
}
function footAI(c, dt) {
  const A = ARENA, b = ball, sk = c.ai.skill, ai = c.ai;
  const goalZ = c.team === 0 ? -A.hz : A.hz, own = -goalZ;
  const dist = Math.hypot(b.x - c.x, b.z - c.z), tl = clamp(dist / Math.max(Math.abs(c.v), 16), 0, 1.1);
  const px = clamp(b.x + b.vx * tl, -A.hx + 2, A.hx - 2), pz = clamp(b.z + b.vz * tl, -A.hz + 2, A.hz - 2);
  let tx, tz, stop = false;
  const danger = Math.abs(pz - own) < 30;
  if (ai.role === 'att' || danger) {
    let gx = -px, gz = goalZ - pz; const gl = Math.hypot(gx, gz) || 1; gx /= gl; gz /= gl;
    const behind = ((px - c.x) * gx + (pz - c.z) * gz) / (dist || 1);
    if (behind > 0.25) { tx = px - gx * 2.6; tz = pz - gz * 2.6; }
    else { const side = ((c.x - px) * -gz + (c.z - pz) * gx) > 0 ? 1 : -1; tx = px - gx * 9 + -gz * side * 7; tz = pz - gz * 9 + gx * side * 7; }
  } else { tx = px * 0.5; tz = own * 0.6 + pz * 0.3; stop = Math.hypot(tx - c.x, tz - c.z) < 6; }
  tx = clamp(tx, -A.hx + 2.5, A.hx - 2.5); tz = clamp(tz, -A.hz + 2.5, A.hz - 2.5);
  const want = stop ? Math.atan2(-(b.x - c.x), -(b.z - c.z)) : Math.atan2(-(tx - c.x), -(tz - c.z));
  const ang = wrap(want - c.h), steer = clamp(-ang * 2.6, -1, 1);
  let gas = 1, brake = 0;
  if (stop) { gas = 0; brake = c.v > 1.5 ? 0.8 : 0; }
  else if (Math.abs(ang) > 1.3 && c.v > 13) { gas = 0; brake = 0.7; }
  if (c.v > c.phys.vmax * sk.speed * 0.85) gas = 0;
  const boost = !stop && Math.abs(ang) < 0.22 && dist > 16 && c.boost > 12 && setup.diff > 0 && c.y < 0.1;
  if (ai.jumpT > 0) ai.jumpT -= dt;
  else if (b.y > 3.4 && b.y < 9.5 && dist < 7.5 && c.y < 0.1 && Math.random() < sk.corner) ai.jumpT = 0.4;
  if (ai.stuck > 0) { ai.stuck -= dt; return { steer: -steer, gas: 0, brake: 1 }; }
  if (Math.abs(c.v) < 1 && !stop) { ai.still = (ai.still || 0) + dt; if (ai.still > 1) { ai.stuck = 0.7; ai.still = 0; } } else ai.still = 0;
  return { steer, gas, brake, boost, jump: ai.jumpT > 0 };
}
let roleT = 0;
function stepFoot(dt) {
  const A = ARENA;
  if (G.freeze > 0) {
    G.freeze -= dt;
    if (G.freeze <= 0) { $('banner').hidden = true; if (G.ended) return endFoot(); kickoff(); }
    else if (G.freeze < 1.2 && !G.reset && !G.ended) { G.reset = true; kickoff(); $('banner').textContent = 'PRÊT'; $('banner').style.color = '#fff'; }
    if (G.reset || G.ended) { syncBall(dt); return; }
  }
  roleT -= dt;
  if (roleT <= 0) { roleT = 0.5; for (const t of [0, 1]) { let bc = null, bd = 1e9; for (const c of cars) if (c.team === t) { const d = Math.hypot(ball.x - c.x, ball.z - c.z); c.ai.role = 'def'; if (d < bd) { bd = d; bc = c; } } if (bc) bc.ai.role = 'att'; } }
  raceTime += dt;
  for (const c of cars) { const inp = c.isPlayer ? playerInput() : footAI(c, dt); c.inp = inp; stepCar(c, inp, dt); }
  collide(cars);
  for (const p of world.pads) {
    if (p.t > 0) { p.t -= dt; if (p.t <= 0) p.mesh.visible = true; continue; }
    for (const c of cars) if (c.y < 1 && Math.abs(c.x - p.x) < 2.4 && Math.abs(c.z - p.z) < 2.4 && c.boost < 99) { c.boost = Math.min(100, c.boost + 45); p.t = 6; p.mesh.visible = false; if (c.isPlayer) audio.beep(880, 0.07); break; }
  }
  if (G.freeze <= 0) {
    const scored = stepBall(dt);
    if (scored >= 0) {
      G.score[scored]++; if (ball.last && ball.last.team === scored) ball.last.goals++;
      const col = new THREE.Color(TEAM_COL[scored]);
      fx.burst(ball.x, ball.y, ball.z, col.r * 4, col.g * 4, col.b * 4, 140, 34);
      $('banner').hidden = false; $('banner').textContent = 'BUT !'; $('banner').style.color = '#' + col.getHexString();
      $('sc-b').textContent = G.score[0]; $('sc-o').textContent = G.score[1];
      audio.beep(scored === 0 ? 880 : 330, 0.5);
      G.freeze = 2.6; G.reset = false;
      ball.vx *= 0.2; ball.vz *= 0.2;
    }
    G.timeLeft -= dt;
    if (G.timeLeft <= 0 && G.freeze <= 0) { G.timeLeft = 0; G.ended = true; G.freeze = 1.6; $('banner').hidden = false; $('banner').textContent = 'FIN DU MATCH'; $('banner').style.color = '#fff'; }
  } else stepBall(dt);
  syncBall(dt);
  void A;
}
function syncBall(dt) {
  const m = world.ball, r = ARENA.ballR;
  m.position.set(ball.x, ball.y, ball.z);
  m.rotation.x += ball.vz * dt / r; m.rotation.z -= ball.vx * dt / r;
  const s = clamp(3.8 - ball.y * 0.12, 1.2, 3.8);
  world.ballShadow.position.set(ball.x, 0.03, ball.z); world.ballShadow.scale.set(s, s, 1); world.ballShadow.material.opacity = clamp(1 - ball.y / 22, 0.2, 1);
}

// ---------- entrées ----------
const keys = { left: false, right: false, gas: false, brake: false, boost: false, act: false, drift: false };
const KEYMAP = { ArrowLeft: 'left', KeyA: 'left', ArrowRight: 'right', KeyD: 'right', ArrowUp: 'gas', KeyW: 'gas', ArrowDown: 'brake', KeyS: 'brake', Space: 'act', ShiftLeft: 'boost', ShiftRight: 'boost', KeyX: 'boost', ControlLeft: 'drift', ControlRight: 'drift', KeyV: 'drift' };
addEventListener('keydown', (e) => { const k = KEYMAP[e.code]; if (k) { keys[k] = true; if (mode === 'race' || mode === 'count') e.preventDefault(); } if ((e.code === 'Escape' || e.code === 'KeyP') && (mode === 'race' || mode === 'pause')) togglePause(); if (e.code === 'KeyC' && (mode === 'race' || mode === 'count')) toggleView(); if (e.code === 'KeyL' && (mode === 'race' || mode === 'count')) toggleLine(); if (e.code === 'KeyR' && e.target.tagName !== 'INPUT') radioStation(1); if (e.code === 'KeyT' && e.target.tagName !== 'INPUT') radioSkip(); });
addEventListener('keyup', (e) => { const k = KEYMAP[e.code]; if (k) keys[k] = false; });
for (const [id, k] of [['k-left', 'left'], ['k-right', 'right'], ['k-gas', 'gas'], ['k-brake', 'brake'], ['k-boost', 'boost'], ['k-act', 'act'], ['k-drift', 'drift']]) {
  const el = $(id);
  const set = (v) => { keys[k] = v; el.classList.toggle('on', v); };
  el.addEventListener('pointerdown', (e) => { e.preventDefault(); try { el.setPointerCapture(e.pointerId); } catch (err) { /* sans capture */ } set(true); });
  for (const ev of ['pointerup', 'pointercancel', 'lostpointercapture']) el.addEventListener(ev, () => set(false));
  el.addEventListener('contextmenu', (e) => e.preventDefault());
}
function playerInput() {
  const steer = clamp((keys.right ? 1 : 0) - (keys.left ? 1 : 0) + pad.steer, -1, 1);
  const brake = Math.max(keys.brake ? 1 : 0, pad.brake);
  const gas = brake > 0.1 ? 0 : Math.max(opts.autoGas || keys.gas ? 1 : 0, pad.gas);
  const act = keys.act || pad.act, actMode = G.type === 'foot' || G.type === 'items';
  return { steer, gas, brake, boost: keys.boost || pad.boost, jump: act, use: act, drift: keys.drift || pad.drift || (!actMode && keys.act && !(player && player.fly)), fly: !actMode && (keys.act || pad.fly) };
}

// ---------- manette (Xbox ou compatible) ----------
// En course : gâchette droite = accélérer, gâchette gauche = freiner, X = déraper, B ou RB = boost, A = saut / objet (sinon accélérer),
// stick gauche ou croix = tourner, Start = pause. Dans les menus : croix ou stick = se déplacer, A = valider, B = retour.
const pad = { steer: 0, gas: 0, brake: 0, boost: false, act: false, drift: false, prev: [], navT: 0, used: false };
const SCREEN_PRIORITY = ['pause', 'results', 'setup', 'gp', 'garage', 'options', 'editor', 'menu'];
function padNav(dx, dy) {
  const scr = SCREEN_PRIORITY.map($).find(e => !e.hidden); if (!scr) return;
  const items = [...scr.querySelectorAll('button, input')].filter(e => e.offsetParent !== null);
  if (!items.length) return;
  const cur = document.activeElement;
  if (!items.includes(cur)) { (scr.querySelector('.btn.primary') || items[0]).focus(); return; }
  if (cur.tagName === 'INPUT' && dx) { cur.value = clamp(+cur.value + dx * (+cur.step || 1), +cur.min, +cur.max); cur.dispatchEvent(new Event('input')); return; }
  const r = cur.getBoundingClientRect(), cx = r.left + r.width / 2, cy = r.top + r.height / 2;
  let bestEl = null, bestD = 1e9;
  for (const e of items) {
    if (e === cur) continue;
    const q = e.getBoundingClientRect(), ex = q.left + q.width / 2 - cx, ey = q.top + q.height / 2 - cy;
    const along = ex * dx + ey * dy, across = Math.abs(ex * dy) + Math.abs(ey * dx);
    if (along < 4) continue;
    const d = along + across * 2.5;
    if (d < bestD) { bestD = d; bestEl = e; }
  }
  if (bestEl) { bestEl.focus(); bestEl.scrollIntoView({ block: 'nearest', inline: 'nearest' }); }
}
function pollPad(dt) {
  let g = null;
  try { const gps = navigator.getGamepads ? navigator.getGamepads() : []; for (const x of gps) if (x && x.connected && x.buttons.length >= 10) { g = x; break; } } catch (e) { g = null; }
  pad.g = g;
  if (!g) { pad.steer = pad.gas = pad.brake = 0; pad.boost = pad.act = pad.drift = false; return; }
  const val = (i) => { const b = g.buttons[i]; return b ? Math.max(b.value || 0, b.pressed ? 1 : 0) : 0; };
  const hit = (i) => val(i) > 0.5 && !pad.prev[i];
  let sx = g.axes[0] || 0; const sy = g.axes[1] || 0;
  sx = Math.abs(sx) < 0.15 ? 0 : (sx - Math.sign(sx) * 0.15) / 0.85;
  const steer = val(14) ? -1 : val(15) ? 1 : sx;
  const actMode = G.type === 'foot' || G.type === 'items';
  pad.steer = steer; pad.gas = Math.max(val(7), actMode ? 0 : val(0)); pad.brake = val(6); pad.drift = val(2) > 0.5; pad.fly = val(4) > 0.5;
  pad.boost = val(1) > 0.5 || val(5) > 0.5; pad.act = actMode && (val(0) > 0.5 || val(4) > 0.5);
  if (!pad.used && (Math.abs(steer) > 0.3 || g.buttons.some(b => b.pressed))) { pad.used = true; app.classList.add('pad'); audio.initAudio(); }
  if (OW.open) {   // carte : stick pour se déplacer, gâchettes pour zoomer, A pour poser la balise, Y pour le voyage rapide, B ou Vue pour fermer
    pad.steer = pad.gas = pad.brake = 0; pad.boost = pad.act = pad.drift = false;
    if (hit(1) || hit(8)) closeMap(); else if (hit(0)) worldMap.tapCenter(); else if (hit(3) && worldMap.sel) travelTo(worldMap.sel.x, worldMap.sel.z);
  } else if (mode === 'race' || mode === 'count') {
    if (hit(8) && mode === 'race') openMap();
    if (hit(2) && OW.evNear && mode === 'race' && Math.abs(player.v) < 4) startEvent(OW.evNear);   // X à l'arrêt devant un départ
    if (hit(9) && mode === 'race') togglePause();
    if (hit(3)) toggleView();
    if (hit(12)) radioStation(1); if (hit(13)) radioSkip();
  } else {
    pad.steer = pad.gas = pad.brake = 0; pad.boost = pad.act = pad.drift = false;
    if (hit(9) && mode === 'pause') togglePause();
    else if (hit(0)) { const el = document.activeElement; if (el && el !== document.body && el.offsetParent !== null) el.click(); else padNav(0, 1); }
    else if (hit(1)) window.__nnBack();
    else {
      const dx = val(14) ? -1 : val(15) ? 1 : Math.abs(sx) > 0.6 ? Math.sign(sx) : 0;
      const dy = val(12) ? -1 : val(13) ? 1 : Math.abs(sy) > 0.6 ? Math.sign(sy) : 0;
      pad.navT -= dt;
      if (!dx && !dy) pad.navT = 0;
      else if (pad.navT <= 0) { pad.navT = 0.22; Math.abs(dx) >= Math.abs(dy) && dx ? padNav(dx, 0) : padNav(0, dy); }
    }
  }
  for (let i = 0; i < g.buttons.length; i++) pad.prev[i] = val(i) > 0.5;
}
addEventListener('touchstart', () => { if (pad.used) { pad.used = false; app.classList.remove('pad'); } }, { passive: true });

// ---------- caméra ----------
let camH = 0, camRoll = 0, garageAng = 0.6, garageDrag = null, demoAng = 0, chaseSnap = true;
const camPos = new THREE.Vector3(), camLook = new THREE.Vector3();
function setFov(f, dt) { if (Math.abs(camera.fov - f) > 0.05) { camera.fov += (f - camera.fov) * (dt ? 1 - Math.exp(-4 * dt) : 1); camera.updateProjectionMatrix(); } }
// vue à la première personne : au-dessus du capot (voiture) ou dans le casque du pilote (moto)
function cockpitCam(c, dt, snap) {
  if (c.vis.rider) c.vis.rider.visible = false;                       // on est le pilote : on ne voit pas sa propre tête
  const k = c.vis.cockpit, ch = Math.cos(c.h), sh = Math.sin(c.h);
  const shake = (c.bump || 0) * 0.08 + clamp(Math.abs(c.v) / 95, 0, 1) * 0.006;
  camera.position.set(c.x + k.x * ch + k.z * sh + (Math.random() - 0.5) * shake, c.y + k.y + (Math.random() - 0.5) * shake, c.z - k.x * sh + k.z * ch);
  camLook.set(camera.position.x - sh * 30, camera.position.y - 1.6 + c.vy * 0.05, camera.position.z - ch * 30);
  camera.lookAt(camLook);
  camera.rotateZ(c.vis.moto ? c.vis.roll : c.vis.roll * 0.5);
  camH = c.h;
  setFov(70 + clamp(Math.abs(c.v) / 95, 0, 1) * 12 + (c.boosting ? 5 : 0), snap ? 0 : dt);
  c.bump = (c.bump || 0) * Math.exp(-6 * dt);
}
function chaseCam(c, dt, snap) {
  if (opts.vue === 'int' && c.vis.cockpit) return cockpitCam(c, dt, snap);
  if (c.vis.rider) c.vis.rider.visible = true;
  const portrait = H > W;
  const ratio = clamp(Math.abs(c.v) / 95, 0, 1), moto = c.vis.moto;
  // la moto se suit de plus près : la caméra reste dans son axe et se penche un peu avec elle
  camH = snap ? c.h : camH + wrap(c.h - camH) * (1 - Math.exp(-(moto ? 10 : 5.5) * dt));
  // le champ de vision s'élargit avec la vitesse ; la caméra se rapproche d'autant pour que le véhicule garde la même taille
  const fov0 = portrait ? 72 : 54, fov = fov0 + ratio * 12 + (c.boosting ? 5 : 0) + clamp((Math.abs(c.v) - 95) / 600, 0, 1) * 24;
  const dist = (portrait ? 8.2 : (moto ? 4.9 : 5.6)) * (0.6 + 0.4 * c.scale) * Math.tan(fov0 * Math.PI / 360) / Math.tan(camera.fov * Math.PI / 360), hgt = (portrait ? 2.5 : (moto ? 2.0 : 1.6)) + c.y * (c.fly ? 1 : 0.8);
  let x = c.x + Math.sin(camH) * dist, z = c.z + Math.cos(camH) * dist;
  const i = T.nearest(x, z, c.idx, 10), d = T.lateral(x, z, i);
  if (Math.abs(d) > T.limit + 0.5) { const s = Math.sign(d), p = Math.abs(d) - T.limit - 0.5; x -= -T.tz[i] * s * p; z -= T.tx[i] * s * p; }
  const shake = (c.bump || 0) * 0.25 + ratio * ratio * 0.012 + (c.boosting ? 0.02 : 0);
  const gC = c.gY || 0, gCam = G.solid ? Math.max(gC, groundAt(x, z, c.idx) + 0.8) : 0;
  camPos.set(x + (Math.random() - 0.5) * shake, Math.max(hgt + gC, gCam + 0.6) + (Math.random() - 0.5) * shake, z);
  camera.position.copy(camPos); // position rigide : pas de retard qui éloignerait le véhicule à haute vitesse
  camLook.set(c.x - Math.sin(camH) * 7, (moto ? 0.45 : 0.85) + c.y * (c.fly ? 1 : 0.8) + gC, c.z - Math.cos(camH) * 7);
  camera.lookAt(camLook);
  camRoll += ((moto ? c.vis.roll * 0.3 : clamp(-c.yaw * 0.07, -0.05, 0.05)) - camRoll) * (1 - Math.exp(-5 * dt)); camera.rotateZ(camRoll);
  setFov(fov, snap ? 0 : dt);
  c.bump = (c.bump || 0) * Math.exp(-6 * dt);
}
// caméra du foot : placée derrière la voiture, dans l'axe du ballon
function ballCam(c, dt, snap) {
  const A = ARENA, portrait = H > W;
  const toBall = Math.atan2(-(ball.x - c.x), -(ball.z - c.z)), dist2 = Math.hypot(ball.x - c.x, ball.z - c.z);
  const want = dist2 < 5 ? c.h : toBall;
  camH = snap ? want : camH + wrap(want - camH) * (1 - Math.exp(-4.5 * dt));
  const dist = portrait ? 12 : 8.2;
  const x = clamp(c.x + Math.sin(camH) * dist, -A.hx + 0.6, A.hx - 0.6), z = clamp(c.z + Math.cos(camH) * dist, -A.hz - A.goalD + 0.8, A.hz + A.goalD - 0.8);
  const shake = (c.bump || 0) * 0.25;
  camera.position.set(x + (Math.random() - 0.5) * shake, (portrait ? 4 : 3) + c.y * 0.75, z);
  const k = clamp(8 / Math.max(dist2, 8), 0.15, 0.5);
  camLook.set(c.x + (ball.x - c.x) * k, 1.1 + c.y * 0.6 + (ball.y - 1.7) * 0.3 * k * 2, c.z + (ball.z - c.z) * k);
  camera.lookAt(camLook);
  setFov(portrait ? 78 : 64, snap ? 0 : dt);
  c.bump = (c.bump || 0) * Math.exp(-6 * dt);
}
function orbitCam(c, ang, radius, hgt, shift) {
  const portrait = H > W;
  const r = radius * (portrait ? 1.35 : 1);
  camera.position.set(c.x + Math.sin(ang) * r, hgt, c.z + Math.cos(ang) * r);
  camLook.set(c.x, 0.6, c.z);
  if (shift && !portrait) { const rx = Math.cos(ang), rz = -Math.sin(ang); camera.position.x += rx * shift; camera.position.z += rz * shift; camLook.x += rx * shift; camLook.z += rz * shift; }
  if (shift && portrait) { camLook.y -= 1.2; camera.position.y -= 0.2; }
  camera.lookAt(camLook);
  setFov(46, 0);
}
canvas.addEventListener('pointerdown', (e) => { if (mode === 'garage') garageDrag = { x: e.clientX, a: garageAng }; });
addEventListener('pointermove', (e) => { if (garageDrag && mode === 'garage') garageAng = garageDrag.a - (e.clientX - garageDrag.x) * 0.01; });
addEventListener('pointerup', () => { garageDrag = null; });

// ---------- interface ----------
const screens = ['loading', 'menu', 'setup', 'gp', 'garage', 'options', 'editor', 'hud', 'pause', 'results'];
function show(...ids) { for (const s of screens) $(s).hidden = !ids.includes(s); $('radio').hidden = !(ids.includes('menu') || ids.includes('hud')); $('radio').classList.toggle('menu', ids.includes('menu'));
  if (ids.includes('results')) { $('r-next').hidden = !(gp.on && !gp.done); $('r-again').hidden = gp.on; $('r-menu').textContent = gp.on && !gp.done ? 'Abandonner' : 'Menu'; } }
const fmt = (t) => { const m = Math.floor(t / 60), s = t - m * 60; return m + ':' + (s < 10 ? '0' : '') + s.toFixed(2); };
const fmtShort = (t) => { t = Math.max(0, Math.ceil(t)); return Math.floor(t / 60) + ':' + String(t % 60).padStart(2, '0'); };
const ordinal = (n) => n === 1 ? '1er' : n + 'e';
let flashT = 0;
function flash(msg) { $('h-msg').textContent = msg; flashT = 3; }
let toastT = 0;
function toast(msg) { $('toast').textContent = msg; $('toast').hidden = false; toastT = 4; }
function refreshCash() { for (const el of document.querySelectorAll('.cash')) el.textContent = Math.round(eco.cash).toLocaleString('fr-FR'); }
// musique : démarre au premier appui (les navigateurs l'exigent)
const wake = () => { audio.initAudio(); music.setVolume(opts.volMus); if (opts.radio === 'off') music.stop(); else if (!music.current()) music.play(opts.radio); };
// radio : stations, morceau suivant, affichage du titre en cours
function radioText() { const n = music.now(); $('rd-txt').textContent = opts.radio === 'off' ? 'Radio coupée' : n.station.nom + (n.station.freq ? ' ' + n.station.freq : '') + (n.titre ? ' · ' + n.titre : ''); }
music.listen(radioText);
function radioStation(dir) { audio.initAudio(); music.setVolume(opts.volMus); const s = opts.radio === 'off' ? (music.play(music.station().id), music.station()) : music.nextStation(dir); opts.radio = s.id; store.set('opts', opts); radioText(); }
function radioSkip() { audio.initAudio(); music.setVolume(opts.volMus); if (opts.radio === 'off') return radioStation(1); music.nextTrack(1); }
function persoInfo() { const n = music.persoCount(); $('o-perso').textContent = n ? n + (n > 1 ? ' morceaux' : ' morceau') + ' dans « Ma musique »' : 'Aucun morceau pour l\'instant'; }
function chips(el, items, get, set) {
  el.textContent = '';
  items.forEach(([val, label]) => {
    const b = document.createElement('button'); b.className = 'chip'; b.type = 'button'; b.textContent = label;
    b.setAttribute('aria-pressed', String(get() === val));
    b.addEventListener('click', () => { set(val); for (const o of el.children) o.setAttribute('aria-pressed', 'false'); b.setAttribute('aria-pressed', 'true'); });
    el.appendChild(b);
  });
}
const trackCache = TRACKS.map(makeTrack);
function drawPath(g, Tk, w, h, padPx, color, lw) {
  let x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
  for (let i = 0; i < Tk.N; i++) { x0 = Math.min(x0, Tk.px[i]); x1 = Math.max(x1, Tk.px[i]); z0 = Math.min(z0, Tk.pz[i]); z1 = Math.max(z1, Tk.pz[i]); }
  const sc = Math.min((w - padPx * 2) / (x1 - x0), (h - padPx * 2) / (z1 - z0)), ox = (w - (x1 - x0) * sc) / 2 - x0 * sc, oz = (h - (z1 - z0) * sc) / 2 - z0 * sc;
  g.beginPath(); for (let i = 0; i <= Tk.N; i += 2) { const j = i % Tk.N; i ? g.lineTo(Tk.px[j] * sc + ox, Tk.pz[j] * sc + oz) : g.moveTo(Tk.px[j] * sc + ox, Tk.pz[j] * sc + oz); }
  g.closePath(); g.strokeStyle = color; g.lineWidth = lw; g.lineJoin = 'round'; g.stroke();
  return { sc, ox, oz };
}
let setupType = 'race';
function buildSetup(type) {
  setupType = type;
  $('s-title').textContent = { foot: 'Foot Turbo', items: 'Course à bonus', chrono: 'Contre-la-montre', elim: 'Élimination', free: 'Balade libre' }[type] || 'Choix de la course';
  for (const el of document.querySelectorAll('#setup [data-for]')) el.hidden = !el.dataset.for.split(' ').includes(type);
  const el = $('tracks'); el.textContent = '';
  // familles de circuits, pour retrouver vite un circuit parmi tous
  const fam = (t) => t.perso !== undefined ? 'atelier' : t.regles ? 'special' : t.theme.env === 'nature' ? 'nature' : 'ville';
  const FAMS = [['tous', 'Tous'], ['ville', 'Ville'], ['nature', 'Nature'], ['special', 'Spéciaux'], ['atelier', 'Atelier']];
  if (!FAMS.some(f => f[0] === setup.fam)) setup.fam = 'tous';
  const cards = [];
  TRACKS.forEach((t, i) => {
    const b = document.createElement('button'); b.className = 'track'; b.type = 'button'; b.setAttribute('aria-pressed', String(setup.track === i)); b.dataset.fam = fam(t);
    const cv = document.createElement('canvas'); cv.width = 232; cv.height = 124; b.appendChild(cv);
    const g = cv.getContext('2d'); const col = '#' + new THREE.Color(t.theme.env === 'nature' ? t.theme.c : t.theme.a).getHexString();
    g.shadowColor = col; g.shadowBlur = 12; drawPath(g, trackCache[i], 232, 124, 14, col, 5);
    const nm = document.createElement('b'); nm.textContent = (t.nouveau ? '★ ' : '') + t.nom; b.appendChild(nm);
    const ds = document.createElement('small'); ds.textContent = (t.perso !== undefined ? 'Atelier' : t.desc) + ' · ' + (trackCache[i].L / 1000).toFixed(1) + ' km · ' + Math.round(trackCache[i].half * 2) + ' m'; b.appendChild(ds);
    const rc = document.createElement('em'); rc.textContent = best[t.id] ? 'Record ' + fmt(best[t.id]) : 'Pas encore de record'; b.appendChild(rc);
    b.addEventListener('click', () => { setup.track = i; for (const o of el.children) o.setAttribute('aria-pressed', 'false'); b.setAttribute('aria-pressed', 'true'); });
    el.appendChild(b); cards.push(b);
  });
  const filtre = () => {
    let n = 0; for (const b of cards) { b.hidden = setup.fam !== 'tous' && b.dataset.fam !== setup.fam; if (!b.hidden) n++; }
    cnt.textContent = n + ' circuit' + (n > 1 ? 's' : ''); el.scrollLeft = 0;
    const sel = cards[setup.track]; if (sel && !sel.hidden) requestAnimationFrame(() => { el.scrollLeft = Math.max(0, sel.offsetLeft - el.offsetLeft - 8); });
  };
  const cats = $('tcats'); chips(cats, FAMS, () => setup.fam, (v) => { setup.fam = v; filtre(); });
  const cnt = document.createElement('span'); cnt.className = 'count'; cats.appendChild(cnt);
  // molette de la souris : défile la liste horizontalement
  el.onwheel = (e) => { if (Math.abs(e.deltaY) > Math.abs(e.deltaX)) { el.scrollLeft += e.deltaY; e.preventDefault(); } };
  filtre();
  chips($('diffs'), DIFFS.map((d, i) => [i, d.nom]), () => setup.diff, (v) => { setup.diff = v; });
  chips($('laps'), [[1, '1'], [3, '3'], [5, '5'], [10, '10'], [25, '25'], [99, '99']], () => setup.laps, (v) => { setup.laps = v; });
  chips($('ambs'), [['def', "D'origine"], ['jour', 'Jour'], ['aube', 'Aube'], ['nuit', 'Nuit'], ['brouillard', 'Brouillard'], ['orage', 'Orage violent'], ['blizzard', 'Blizzard'], ['sable', 'Tempête de sable']], () => setup.amb, (v) => { setup.amb = v; });
  chips($('lignes'), [[false, 'Masquée'], [true, 'Affichée']], () => opts.ligne, (v) => { opts.ligne = v; store.set('opts', opts); });
  chips($('obst'), [[0, 'Aucun'], [1, 'Parfois'], [2, 'Souvent'], [3, 'Chaos']], () => setup.obst, (v) => { setup.obst = v; });
  chips($('bots'), [[1, '1'], [3, '3'], [5, '5'], [7, '7'], [11, '11'], [15, '15'], [23, '23'], [31, '31']], () => setup.bots, (v) => { setup.bots = v; });
  chips($('routes'), [['monde', 'Monde ouvert · 62 km, six régions'], ['libre', 'Route des Prés · circulation'], ['ligne', 'Ligne Droite · sans circulation']], () => setup.route, (v) => { setup.route = v; });
  chips($('teams'), [[1, '1 contre 1'], [2, '2 contre 2'], [3, '3 contre 3']], () => setup.team, (v) => { setup.team = v; });
  chips($('durs'), [[120, '2 min'], [180, '3 min'], [300, '5 min']], () => setup.dur, (v) => { setup.dur = v; });
}
function buildOptions() {
  chips($('o-qual'), [['auto', 'Auto'], ['ultra', 'Ultra'], ['haute', 'Élevés'], ['moyenne', 'Moyens'], ['basse', 'Bas']], () => opts.qual, (v) => { opts.qual = v; store.set('opts', opts); changeQuality(); });
  chips($('o-ligne'), [[false, 'Masquée'], [true, 'Affichée']], () => opts.ligne, (v) => { opts.ligne = v; store.set('opts', opts); });
  chips($('o-gas'), [[false, 'Manuel'], [true, 'Automatique']], () => opts.autoGas, (v) => { opts.autoGas = v; store.set('opts', opts); });
  chips($('o-snd'), [[true, 'Activé'], [false, 'Coupé']], () => opts.son, (v) => { opts.son = v; store.set('opts', opts); audio.setSound(v); });
  chips($('o-voix'), [[true, 'Activées'], [false, 'Coupées']], () => opts.voix, (v) => { opts.voix = v; store.set('opts', opts); setVoix(v); });
  chips($('o-mus'), [['off', 'Coupée'], ...music.STATIONS.map(s => [s.id, s.nom + (s.freq ? ' ' + s.freq : '')])], () => opts.radio, (v) => { opts.radio = v; store.set('opts', opts); audio.initAudio(); music.setVolume(opts.volMus); if (v === 'off') music.stop(); else music.play(v); radioText(); });
  persoInfo();
  chips($('o-vol'), [[0.25, '25 %'], [0.5, '50 %'], [0.75, '75 %'], [1, '100 %']], () => opts.volMus, (v) => { opts.volMus = v; store.set('opts', opts); music.setVolume(v); });
  $('o-info').textContent = 'Manette : gâchette droite pour accélérer, gâchette gauche pour freiner, X pour déraper, B pour le boost, A pour sauter ou lancer un objet, Y pour changer de vue, croix haut pour changer de station, croix bas pour le morceau suivant, Start pour la pause. Voiture volante : Espace ou LB pour monter. Clavier : R pour la station, T pour le morceau, flèches ou ZQSD, Maj pour le boost, Ctrl ou V pour déraper (Espace aussi hors Foot et Bonus), Espace pour sauter ou lancer un objet, C pour la vue, L pour la ligne de trajectoire. Monde ouvert : M (ou le bouton Vue de la manette) ouvre la carte ; on y pose une balise GPS d\'un toucher, d\'un clic, avec Entrée ou A, et F ou Y lance le voyage rapide.';
}
function changeQuality() {
  pickQuality(); setupPost();
  show('loading'); $('loadmsg').textContent = 'Mise à jour des graphismes…';
  setTimeout(() => { worldKey = ''; startDemo(); show('options'); }, 30);
}
function hudFor(type) {
  const race = type === 'race' || type === 'items' || type === 'elim';
  $('h-posbox').hidden = !race; $('h-lapbox').hidden = type === 'foot' || type === 'elim';
  $('h-laplabel').textContent = type === 'free' ? 'Distance' : 'Tour'; $('h-lapsfx').hidden = type === 'free';
  $('score').hidden = type !== 'foot'; $('mini').hidden = type === 'foot';
  $('bevent').hidden = true; OW.evNear = null;
  { const ow = type === 'free' && T && T.def.ouvert; $('bcarte').hidden = !ow; $('mini').classList.toggle('radar', !!ow); $('actban').hidden = true; if (ow) { buildActs(); mapImage(world); } else OW.acts = []; }
  const vole = player && player.fly && type !== 'foot' && type !== 'items';
  $('k-act').hidden = !(type === 'foot' || type === 'items' || vole); $('k-actl').textContent = type === 'foot' ? 'SAUT' : vole ? 'VOL' : 'OBJET'; $('h-icon').hidden = true; $('ink').hidden = true;
  $('k-boost').hidden = type === 'items'; $('boostbar').hidden = type === 'items'; $('bligne').hidden = type === 'foot' || type === 'free';
  $('k-gas').hidden = opts.autoGas; $('h-item').textContent = ''; $('h-drift').textContent = ''; $('h-msg').textContent = ''; $('wrong').hidden = true; $('banner').hidden = true;
  $('h-tot').textContent = cars.length; $('h-laps').textContent = G.laps; $('h-lap').textContent = type === 'free' ? '0.0' : 1;
  $('sc-b').textContent = 0; $('sc-o').textContent = 0;
}

// garage
let gCar = null;
// niveau maximal débloqué pour chaque réglage (au départ : la valeur d'origine du véhicule)
function statCaps(def) { const sv = eco.caps[def.id] || {}, cur = carStats(def), o = {}; for (const [k] of STAT_KEYS) o[k] = Math.max(def.stats[k], sv[k] || 0, cur[k]); return o; }
const gnote = (msg) => { $('gnote').textContent = msg || 'Les réglages sont gardés sur cet appareil.'; };
function pay(cost) { if (eco.cash < cost) { gnote('Pas assez de crédits : il te manque ' + cr(cost - eco.cash) + '.'); audio.beep(180, 0.15); return false; } eco.cash -= cost; saveEco(); refreshCash(); audio.chime(); return true; }
function garageShow(i) {
  selCar = (i + CARS.length) % CARS.length;
  const def = CARS[selCar], mine = owned(def);
  clearGame();
  gCar = makeCarEntity(def, carColor(def), true, 'Toi', DIFFS[1]);
  T.point(T.N - 5, 0, tmp); gCar.x = tmp.x; gCar.z = tmp.z; gCar.h = T.heading(T.N - 5); gCar.idx = T.N - 5;
  $('g-name').textContent = def.nom; gnote(); refreshCash();
  $('g-price').textContent = (def.sur ? 'Hypercar suralimentée · ' : '') + (mine ? 'Dans ton garage' : 'À vendre : ' + cr(def.prix));
  $('g-pick').textContent = mine ? 'Choisir' : 'Acheter';
  const sw = $('swatches'); sw.textContent = '';
  $('gpaint').hidden = gCar.vis.paintMats.length === 0;
  PAINTS.forEach((p) => {
    const b = document.createElement('button'); b.className = 'sw'; b.type = 'button'; b.style.background = '#' + new THREE.Color(p).getHexString();
    b.setAttribute('aria-label', 'Peinture'); b.setAttribute('aria-pressed', String(carColor(def) === p));
    b.addEventListener('click', () => { (tuning[def.id] = tuning[def.id] || {}).couleur = p; store.set('tuning', tuning); setPaint(gCar.vis, p); for (const o of sw.children) o.setAttribute('aria-pressed', 'false'); b.setAttribute('aria-pressed', 'true'); });
    sw.appendChild(b);
  });
  const st = $('stats'); st.textContent = '';
  const cur = carStats(def), caps = statCaps(def);
  STAT_KEYS.forEach(([k, label]) => {
    const row = document.createElement('div'); row.className = 'stat';
    const sp = document.createElement('span'); sp.textContent = label + ' ';
    const out = document.createElement('output'); out.textContent = cur[k] + ' / ' + caps[k];
    const inp = document.createElement('input'); inp.type = 'range'; inp.min = 1; inp.max = caps[k]; inp.step = 1; inp.value = cur[k]; inp.id = 'stat-' + k; inp.disabled = !mine; inp.setAttribute('aria-label', label);
    inp.addEventListener('input', () => {
      const t = tuning[def.id] = tuning[def.id] || {}; t.stats = Object.assign({}, carStats(def), { [k]: +inp.value });
      store.set('tuning', tuning); out.textContent = inp.value + ' / ' + caps[k]; power();
    });
    row.append(sp, out);
    if (mine && caps[k] < 10) {
      const cost = 300 * (caps[k] + 1), up = document.createElement('button'); up.type = 'button'; up.className = 'chip up'; up.textContent = '+1 · ' + cr(cost);
      up.addEventListener('click', () => { if (!pay(cost)) return; (eco.caps[def.id] = eco.caps[def.id] || {})[k] = caps[k] + 1; saveEco();
        const t = tuning[def.id] = tuning[def.id] || {}; t.stats = Object.assign({}, carStats(def), { [k]: caps[k] + 1 }); store.set('tuning', tuning); garageShow(selCar); });
      row.append(up);
    }
    row.append(inp); st.appendChild(row);
  });
  // moteur extrême : vitesse de pointe libre, par paliers à débloquer (valable pour tous les véhicules)
  const ex = $('gext'); ex.textContent = ''; ex.hidden = !mine;
  if (mine) {
    const t = tuning[def.id] = tuning[def.id] || {}, setV = (v) => { t.vmaxKmh = clamp(Math.round(v) || 0, 0, eco.extreme); store.set('tuning', tuning); num.value = t.vmaxKmh; power(); };
    const head = document.createElement('div'); head.className = 'label'; head.textContent = 'Moteur extrême'; ex.appendChild(head);
    const num = document.createElement('input'); num.type = 'number'; num.min = 0; num.max = eco.extreme; num.step = 10; num.value = Math.min(t.vmaxKmh || 0, eco.extreme); num.id = 'g-vmax'; num.setAttribute('aria-label', 'Vitesse de pointe en km/h');
    if (eco.extreme) {
      const ch = document.createElement('div'); ch.className = 'chips';
      for (const [v, lab] of [[0, 'Série'], ...EXTREMES.filter(e => e[0] <= eco.extreme).map(e => [e[0], e[0] + ''])]) { const b = document.createElement('button'); b.type = 'button'; b.className = 'chip'; b.textContent = lab; b.addEventListener('click', () => setV(v)); ch.appendChild(b); }
      const row = document.createElement('div'); row.className = 'row'; const sp = document.createElement('span'); sp.textContent = 'km/h (0 = série)'; num.addEventListener('change', () => setV(+num.value)); row.append(num, sp);
      const ar = document.createElement('div'); ar.className = 'stat'; const al = document.createElement('span'); al.textContent = 'Accélération '; const ao = document.createElement('output'); ao.textContent = '× ' + (t.accelX || 1);
      const ai = document.createElement('input'); ai.type = 'range'; ai.min = 1; ai.max = 50; ai.step = 1; ai.value = t.accelX || 1; ai.setAttribute('aria-label', "Multiplicateur d'accélération");
      ai.addEventListener('input', () => { t.accelX = +ai.value; store.set('tuning', tuning); ao.textContent = '× ' + ai.value; }); ar.append(al, ao, ai);
      ex.append(ch, row, ar);
    }
    const nx = EXTREMES.find(e => e[0] > eco.extreme);
    if (nx) { const b = document.createElement('button'); b.type = 'button'; b.className = 'chip up'; b.textContent = 'Débloquer ' + nx[0].toLocaleString('fr-FR') + ' km/h · ' + cr(nx[1]);
      b.addEventListener('click', () => { if (!pay(nx[1])) return; eco.extreme = nx[0]; saveEco(); garageShow(selCar); gnote('Palier débloqué : règle la vitesse de pointe jusqu\'à ' + nx[0].toLocaleString('fr-FR') + ' km/h.'); }); ex.appendChild(b); }
  }
  power();
}
function power() {
  const def = CARS[selCar], s = carStats(def), tn = carTune(def);
  const base = kmhDe(def, s);
  $('g-kmh').textContent = tn.vmaxKmh > 0 ? tn.vmaxKmh.toLocaleString('fr-FR') : base;
  $('g-pow').textContent = Math.round((s.vmax * 1.2 + s.accel * 1.1 + s.mania * 0.8 + s.adher * 0.9) * 25 * (def.sur || 1) ** 2 * (tn.vmaxKmh > 0 ? tn.vmaxKmh / base : 1));
}

// ---------- atelier de circuits ----------
let edSlot = 0, edDirty = false; const edShape = new Set();
function edPreview() {
  const c = customs[edSlot], Tk = makeTrack(circuitDe(c, edSlot, THEMES)), cv = $('e-prev'), g = cv.getContext('2d');
  g.clearRect(0, 0, cv.width, cv.height); const col = '#' + new THREE.Color(THEMES[c.theme].env === 'nature' ? THEMES[c.theme].c : THEMES[c.theme].a).getHexString();
  const mp = drawPath(g, Tk, cv.width, cv.height, 22, 'rgba(255,255,255,0.18)', 2);
  g.shadowColor = col; g.shadowBlur = 10; drawPath(g, Tk, cv.width, cv.height, 22, col, clamp(c.largeur * mp.sc, 2, 60)); g.shadowBlur = 0;
  $('e-info').textContent = (Tk.L / 1000).toFixed(2).replace('.', ',') + ' km · route de ' + c.largeur + ' m · ' + c.obstacles + ' obstacles';
}
function edSave(key) { borner(customs[edSlot]); store.set('customs', customs); edDirty = true; if (!key || ['graine', 'virages', 'taille', 'chaos', 'largeur'].includes(key)) edShape.add(edSlot); edPreview(); }
function buildEditor() {
  const c = customs[edSlot];
  chips($('e-slots'), customs.map((x, i) => [i, x.nom]), () => edSlot, (v) => { edSlot = v; buildEditor(); });
  chips($('e-themes'), THEME_NOMS.map((n, i) => [i, n]), () => c.theme, (v) => { c.theme = v; edSave('theme'); });
  const box = $('e-fields'); box.textContent = '';
  for (const f of CHAMPS) {
    if (f.length === 1) { const h = document.createElement('div'); h.className = 'label sec'; h.textContent = f[0]; box.appendChild(h); continue; }
    const [k, label, min, max, step, , unit] = f, row = document.createElement('div'); row.className = 'field';
    const sp = document.createElement('span'); sp.textContent = label + (unit ? ' (' + unit + ')' : '');
    const num = document.createElement('input'); num.type = 'number'; const rng = document.createElement('input'); rng.type = 'range';
    for (const e of [num, rng]) { e.min = min; e.max = max; e.step = step; e.value = c[k]; e.setAttribute('aria-label', label); }
    num.id = 'e-' + k;
    const set = (v, from) => { c[k] = clamp(+v || 0, min, max); if (from !== num) num.value = c[k]; if (from !== rng) rng.value = c[k]; edSave(k); };
    rng.addEventListener('input', () => set(rng.value, rng)); num.addEventListener('change', () => set(num.value, null));
    row.append(sp, num, rng); box.appendChild(row);
  }
  edPreview();
}
// en quittant l'atelier : les circuits modifiés sont reconstruits et leurs records remis à zéro
function edApply() {
  if (!edDirty) return; edDirty = false; syncCustoms();
  customs.forEach((c, i) => { trackCache[NB_BASE + i] = makeTrack(TRACKS[NB_BASE + i]); if (edShape.has(i)) delete best['perso' + (i + 1)]; });
  edShape.clear(); store.set('best3', best); worldKey = '';
}
function refreshMenu() {
  $('m-car').textContent = CARS[selCar].nom;
  const id = TRACKS[setup.track].id;
  $('m-best').textContent = TRACKS[setup.track].nom + (best[id] ? ' · record ' + fmt(best[id]) : '');
}

// ---------- ligne de trajectoire ----------
function makeLine() {
  if (G.line || !T || !player || G.type === 'foot' || G.type === 'free' || G.type === 'demo') return;
  G.line = buildLine(T, player.phys); G.line.mesh.visible = false; objs.add(G.line.mesh);
}
function toggleLine() {
  opts.ligne = !opts.ligne; store.set('opts', opts);
  if (opts.ligne) makeLine();
  if (G.type !== 'foot' && G.type !== 'free') flash(opts.ligne ? 'Trajectoire affichée' : 'Trajectoire masquée');
}

// ---------- Grand Prix : une coupe de quatre courses, les points s'additionnent, trophée à la clé ----------
const gp = { on: false, done: false, cup: null, race: 0, pts: {}, saved: null, sel: 0 };
const gpSave = store.get('gp', {});
const MEDALS = ['', "Trophée d'or", "Trophée d'argent", 'Trophée de bronze'];
const trackIndex = (id) => Math.max(0, TRACKS.findIndex(t => t.id === id));
// meilleur résultat obtenu dans une coupe : le meilleur rang, et à rang égal la difficulté la plus haute
function gpBest(cup) { const r = gpSave[cup.id]; let b = null; if (r) for (const d in r) if (!b || r[d] < b.rank || (r[d] === b.rank && +d > b.diff)) b = { rank: r[d], diff: +d }; return b; }
function gpInfo() {
  const cup = COUPES[gp.sel]; let or = 0; for (const c of COUPES) { const b = gpBest(c); if (b && b.rank === 1) or++; }
  $('gp-info').textContent = cup.nom + ' : ' + cup.pistes.map(id => TRACKS[trackIndex(id)].nom).join(', ') + '. 3 tours par course, 11 adversaires, points : ' + GP_POINTS.slice(0, 10).join(', ') + '.' + (cup.amb === 'orage' ? ' Toutes les courses se disputent sous l\'orage.' : '') + ' Coupes remportées : ' + or + ' sur ' + COUPES.length + '.';
}
function buildGp() {
  const el = $('cups'); el.textContent = '';
  COUPES.forEach((cup, i) => {
    const b = document.createElement('button'); b.className = 'track cup'; b.type = 'button'; b.setAttribute('aria-pressed', String(gp.sel === i));
    const cv = document.createElement('canvas'); cv.width = 360; cv.height = 110; b.appendChild(cv);
    const g = cv.getContext('2d'); g.shadowColor = cup.col; g.shadowBlur = 8;
    cup.pistes.forEach((id, k) => { g.save(); g.translate(k * 90, 0); drawPath(g, trackCache[trackIndex(id)], 90, 110, 10, cup.col, 3); g.restore(); });
    const nm = document.createElement('b'); nm.textContent = cup.nom; nm.style.color = cup.col; b.appendChild(nm);
    const ds = document.createElement('small'); ds.textContent = cup.desc; b.appendChild(ds);
    const best = gpBest(cup), tr = document.createElement('em'); tr.textContent = best ? (MEDALS[best.rank] || ordinal(best.rank) + ' place') + ' · ' + DIFFS[best.diff].nom : 'Pas encore disputée'; b.appendChild(tr);
    b.addEventListener('click', () => { gp.sel = i; for (const o of el.children) o.setAttribute('aria-pressed', 'false'); b.setAttribute('aria-pressed', 'true'); gpInfo(); });
    el.appendChild(b);
  });
  chips($('gp-diffs'), DIFFS.map((d, i) => [i, d.nom]), () => setup.diff, (v) => { setup.diff = v; });
  chips($('gp-ligne'), [[false, 'Masquée'], [true, 'Affichée']], () => opts.ligne, (v) => { opts.ligne = v; store.set('opts', opts); });
  gpInfo();
}
function gpStart() {
  store.set('setup', setup);
  Object.assign(gp, { on: true, done: false, cup: COUPES[gp.sel], race: 0, pts: {}, saved: { track: setup.track, amb: setup.amb, bots: setup.bots, laps: setup.laps, obst: setup.obst } });
  gpRace();
}
function gpRace() {
  const cup = gp.cup;
  Object.assign(setup, { track: trackIndex(cup.pistes[gp.race]), amb: cup.amb || 'def', bots: 11, laps: 3, obst: 0 });
  startGame('race');
}
// fin ou abandon de la coupe : les réglages de course du joueur sont remis comme avant
function gpEnd() { if (!gp.on) return; Object.assign(setup, gp.saved); gp.on = false; gp.done = false; }
function gpTable(gains) {
  const tb = $('rtable'); tb.textContent = '';
  const order = gp.order, rows = cars.slice().sort((a, b) => (gp.pts[b.name] || 0) - (gp.pts[a.name] || 0) || order.indexOf(a.name) - order.indexOf(b.name));
  rows.forEach((c, i) => {
    const tr = document.createElement('tr'); if (c.isPlayer) tr.className = 'me';
    const cells = [i + 1, c.name + ' · ' + c.def.nom]; if (gains) cells.push('+' + (gains.get(c.name) || 0)); cells.push((gp.pts[c.name] || 0) + ' pts');
    for (const v of cells) { const td = document.createElement('td'); td.textContent = v; tr.appendChild(td); }
    tb.appendChild(tr);
  });
  return rows;
}
function gpResults() {
  const order = standings(), cup = gp.cup, gains = new Map();
  order.forEach((c, i) => { const p = GP_POINTS[i] || 0; gains.set(c.name, p); gp.pts[c.name] = (gp.pts[c.name] || 0) + p; });
  gp.order = order.map(c => c.name);
  const r = order.indexOf(player) + 1, lastRace = gp.race >= cup.pistes.length - 1;
  $('rtitle').textContent = cup.nom + ' · course ' + (gp.race + 1) + '/' + cup.pistes.length;
  $('rsub').textContent = TRACKS[setup.track].nom + ' : ' + (r === 1 ? 'victoire' : ordinal(r) + ' place') + ' (+' + (GP_POINTS[r - 1] || 0) + ' points) · meilleur tour ' + (player.bestLap ? fmt(player.bestLap) : '—');
  gpTable(gains);
  $('r-next').textContent = lastRace ? 'Classement final' : 'Course suivante';
  show('results'); showGains(); audio.skid(0); audio.scrape(0);
}
function gpNext() {
  if (!gp.on || gp.done) return;
  if (gp.race < gp.cup.pistes.length - 1) { gp.race++; gpRace(); return; }
  // classement final : trophée pour le podium, prime selon le rang et la difficulté
  const cup = gp.cup, rows = gpTable(null), rank = rows.indexOf(player) + 1, prize = Math.round(([9000, 5000, 3000][rank - 1] || 800) * (DIFF_GAIN[setup.diff] || 1));
  gp.done = true; eco.cash += prize; saveEco(); refreshCash();
  if (rank <= 3) { const r = gpSave[cup.id] = gpSave[cup.id] || {}; r[setup.diff] = Math.min(r[setup.diff] || 99, rank); store.set('gp', gpSave); }
  $('rtitle').textContent = rank === 1 ? cup.nom + ' remportée !' : cup.nom + ' : ' + ordinal(rank) + ' au classement final';
  $('rsub').textContent = (rank <= 3 ? MEDALS[rank] + ' en ' + DIFFS[setup.diff].nom + ' · ' : 'Pas de trophée cette fois · ') + (gp.pts[player.name] || 0) + ' points';
  $('rgain').textContent = 'Prime de la coupe +' + cr(prize);
  show('results');
  if (rank <= 3) { audio.chime([523, 659, 784, 1047, 1319]); for (const col of [[4, 3, 0.4], [0.4, 3, 4], [4, 0.5, 3]]) fx.burst(player.x, 2.5, player.z, col[0], col[1], col[2], 60, 16); } else audio.chime();
}

// ---------- déroulement ----------
function startDemo() {
  RU = TRACKS[setup.track].regles || REGLES_BASE;
  ensureWorld(String(setup.track));
  G.type = 'demo'; G.boost = true; G.drain = 30; G.regen = 7;
  gridUp(false, 7);
  for (const c of cars) c.lap = 1;
  mode = 'menu'; chaseSnap = true;
}
function toMenu() {
  closeMap(); setWaypoint(null); endEvent(true); edApply(); gpEnd();
  if (!owned(CARS[selCar])) { selCar = CARS.findIndex(c => c.id === store.get('car', '') && owned(c)); if (selCar < 0) selCar = CARS.findIndex(owned); }
  startDemo(); refreshMenu(); refreshCash(); show('menu'); audio.engine(null); audio.skid(0); audio.scrape(0); music.setDuck(1);
}
// gains de la partie : selon le classement, la difficulté, les buts, la distance et les dérapages
function payout() {
  if (G.paid || !player) return null; G.paid = true;
  const lines = [], mul = DIFF_GAIN[setup.diff] || 1, n = cars.length;
  if (G.dr.cur >= 50) G.dr.total += G.dr.cur; G.dr.cur = 0;
  if (G.type === 'race' || G.type === 'items') { const r = player.rank || n; lines.push([ordinal(r) + ' sur ' + n, 700 * (n - r + 1) / n * mul * clamp(G.laps / 3, 0.4, 4) * (n > 1 ? 1 : 0.3)]); if (r === 1 && n > 1) lines.push(['Victoire', 300 * mul]); }
  else if (G.type === 'chrono') lines.push(['Tours bouclés', 120 * Math.min(G.laps, 30)]);
  else if (G.type === 'elim') lines.push([player.rank === 1 ? 'Dernier survivant' : ordinal(player.rank) + ' sur ' + n, (player.rank === 1 ? 1200 : 500 * (n - player.rank) / n) * mul]);
  else if (G.type === 'foot') { const [b, o] = G.score; lines.push(['Buts de ton équipe', 120 * b]); if (b > o) lines.push(['Victoire', 500 * mul]); }
  else if (G.type === 'free') lines.push(['Distance ' + (G.dist / 1000).toFixed(1) + ' km', G.dist / 1000 * 60]);
  if (G.dr.total > 0) lines.push(['Dérapages', G.dr.total / 6]);
  let tot = 0; for (const l of lines) { l[1] = Math.round(l[1]); tot += l[1]; }
  eco.cash += tot; saveEco(); refreshCash();
  return { lines, tot };
}
function showGains() {
  const g = payout(), el = $('rgain'); el.textContent = '';
  if (!g || !g.tot) return;
  el.textContent = g.lines.filter(l => l[1] > 0).map(l => l[0] + ' +' + l[1]).join(' · ') + ' — total +' + cr(g.tot); audio.chime();
}
// quitter ou recommencer une balade libre : la distance et les dérapages sont payés
function settleFree() { if (G.type === 'free' && (mode === 'race' || mode === 'pause')) { const g = payout(); if (g && g.tot) toast('Balade : +' + cr(g.tot)); } }
function startGame(type) {
  closeMap(); setWaypoint(null); G.ev = null;
  if (!gp.on) store.set('setup', setup); store.set('car', CARS[selCar].id);
  show('loading'); $('loadmsg').textContent = type === 'foot' ? 'Foot Turbo' : type === 'free' ? (setup.route === 'ligne' ? ROUTE_LIGNE : setup.route === 'monde' ? ROUTE_MONDE : ROUTE_LIBRE).nom : TRACKS[setup.track].nom;
  setTimeout(() => {
    RU = (type !== 'foot' && type !== 'free' && TRACKS[setup.track].regles) || REGLES_BASE;
    G.dr = { cur: 0, total: 0, hold: 0 }; G.paid = false; G.sonic = false; music.setDuck(1);
    G.type = type; G.ended = false; G.freeze = 0; G.score = [0, 0]; G.dist = 0; G.laps = type === 'elim' ? 999 : setup.laps; G.elimT = ELIM_DELAI;
    if (type === 'foot') {
      ensureWorld('arena'); clearGame();
      G.boost = true; G.drain = 33; G.regen = 0; G.timeLeft = setup.dur;
      const sk = DIFFS[setup.diff], n = setup.team;
      for (let t = 0; t < 2; t++) for (let i = 0; i < n; i++) {
        const isP = t === 0 && i === 0, di = isP ? selCar : (selCar + 1 + t * n + i) % CARS.length;
        const c = makeCarEntity(CARS[di], isP ? carColor(CARS[di]) : TEAM_COL[t], isP, isP ? 'Toi' : BOT_NAMES[(t * 3 + i) % BOT_NAMES.length], sk);
        c.team = t; if (isP) player = c;
        // repère de couleur d'équipe au-dessus de chaque voiture
        const mk = new THREE.Mesh(new THREE.ConeGeometry(0.28, 0.6, 4).rotateX(Math.PI), new THREE.MeshBasicMaterial({ color: new THREE.Color(TEAM_COL[t]).multiplyScalar(2.5) }));
        mk.position.y = 2.3; mk.layers.set(1); c.vis.root.add(mk);
      }
      kickoff(); raceTime = 0;
    } else if (type === 'free') {
      const route = setup.route === 'ligne' || setup.route === 'monde' ? setup.route : 'libre';
      ensureWorld(route); clearGame();
      G.boost = true; G.drain = 30; G.regen = 7;
      player = makeCarEntity(CARS[selCar], carColor(CARS[selCar]), true, 'Toi', DIFFS[1]);
      const fest = route === 'monde' && world.sites ? world.sites.find(s2 => s2.t === 'festival') : null, i0 = fest ? (fest.i + 6) % T.N : 5;   // monde ouvert : on part du festival
      T.point(i0, 2.3, tmp); Object.assign(player, { x: tmp.x, z: tmp.z, h: T.heading(i0), idx: i0, total: i0 });
      if (fest) Object.assign(player, { x: fest.x - fest.ux * 55, z: fest.z - fest.uz * 55, h: Math.atan2(fest.ux, fest.uz), idx: fest.i, total: fest.i });   // sur l'esplanade, face à l'arche et à la route
      if (route === 'libre') spawnTraffic(22); else if (route === 'monde') { spawnTraffic(Q.lite ? 7 : 10); spawnRacers(Q.lite ? 8 : 12); showcase(fest); }
      if (route === 'monde') { OW.welcomed = false; setTimeout(() => { if (isOpenWorld()) { voix('bienvenue', 1); OW.welcomed = true; } }, 3800); }
      if (route !== 'monde') { const pc = obstaclePreset(setup.obst, T.L); spawnObstacles(pc.obstacles, pc.tremplins, pc.turbos); }   // monde ouvert : aucun obstacle sur la route
      raceTime = 0;
    } else {
      ensureWorld(String(setup.track));
      G.boost = type !== 'items'; G.drain = 30; G.regen = 7;
      gridUp(true, type === 'chrono' ? 0 : setup.bots);
      if (type === 'items') spawnBoxes();
      if (opts.ligne) makeLine();
      { const pc = TRACKS[setup.track].contenu || obstaclePreset(setup.obst, T.L); spawnObstacles(pc.obstacles, pc.tremplins, pc.turbos); if (pc.trafic) spawnTraffic(pc.trafic, true); }
    }
    if (type !== 'foot') spawnPuddles();
    hudFor(type); show('hud');
    if (gp.on) flash(gp.cup.nom + ' · course ' + (gp.race + 1) + '/' + gp.cup.pistes.length + ' · ' + TRACKS[setup.track].nom);
    mode = 'count'; countT = 3.2; countN = 4; chaseSnap = true; $('count').hidden = false; $('count').textContent = '';
  }, 30);
}
function finishRace() {
  mode = 'finished'; player.ai.skill = DIFFS[1];
  if (gp.on) return gpResults();
  const r = player.rank;
  $('rtitle').textContent = r === 1 ? 'Victoire !' : ordinal(r) + ' place';
  const id = TRACKS[setup.track].id;
  if (G.type === 'chrono') $('rtitle').textContent = 'Temps : ' + fmt(player.finishTime);
  $('rsub').textContent = 'Meilleur tour ' + (player.bestLap ? fmt(player.bestLap) : '—') + ((G.type === 'race' || G.type === 'chrono') && best[id] ? ' · record du circuit ' + fmt(best[id]) : '');
  fillResults(); show('results'); showGains(); audio.skid(0); audio.scrape(0);
}
function endFoot() {
  mode = 'finished';
  const [b, o] = G.score;
  $('rtitle').textContent = b > o ? 'Victoire !' : b < o ? 'Défaite' : 'Match nul';
  $('rsub').textContent = 'Bleus ' + b + ' – ' + o + ' Orange';
  const tb = $('rtable'); tb.textContent = '';
  cars.slice().sort((x, y) => y.goals - x.goals).forEach((c) => {
    const tr = document.createElement('tr'); if (c.isPlayer) tr.className = 'me';
    for (const v of [c.team === 0 ? 'Bleu' : 'Orange', c.name + ' · ' + c.def.nom, c.goals + (c.goals > 1 ? ' buts' : ' but')]) { const td = document.createElement('td'); td.textContent = v; tr.appendChild(td); }
    tb.appendChild(tr);
  });
  show('results'); showGains(); audio.engine(null); audio.skid(0); audio.scrape(0);
}
function fillResults() {
  const tb = $('rtable'); tb.textContent = '';
  standings().forEach((c, i) => {
    const tr = document.createElement('tr'); if (c.isPlayer) tr.className = 'me';
    for (const v of [i + 1, c.name + ' · ' + c.def.nom, c.out ? 'éliminé' : c.finished ? fmt(c.finishTime) : G.type === 'elim' && mode === 'finished' && c.rank === 1 ? 'vainqueur' : 'en course']) { const td = document.createElement('td'); td.textContent = v; tr.appendChild(td); }
    tb.appendChild(tr);
  });
}
function togglePause() {
  if (mode === 'race') { mode = 'pause'; show('hud', 'pause'); audio.engine(null); audio.skid(0); audio.scrape(0); music.setDuck(0.4); }
  else if (mode === 'pause') { mode = 'race'; show('hud'); music.setDuck(1); }
}
document.addEventListener('visibilitychange', () => { if (document.hidden && mode === 'race') togglePause(); audio.suspend(document.hidden); music.pauseAll(document.hidden); });

$('m-race').onclick = () => { wake(); buildSetup('race'); show('setup'); };
$('m-gp').onclick = () => { wake(); buildGp(); show('gp'); };
$('gp-go').onclick = gpStart;
$('r-next').onclick = gpNext;
$('bligne').onclick = toggleLine;
$('m-items').onclick = () => { wake(); buildSetup('items'); show('setup'); };
$('m-foot').onclick = () => { wake(); buildSetup('foot'); show('setup'); };
$('m-free').onclick = () => { wake(); buildSetup('free'); show('setup'); };
$('m-chrono').onclick = () => { wake(); buildSetup('chrono'); show('setup'); };
$('m-elim').onclick = () => { wake(); buildSetup('elim'); show('setup'); };
$('m-garage').onclick = () => { wake(); mode = 'garage'; G.type = 'demo'; garageShow(selCar); show('garage'); };
$('m-options').onclick = () => { wake(); buildOptions(); show('options'); };
$('m-atelier').onclick = () => { wake(); buildEditor(); show('editor'); };
$('e-seed').onclick = () => { customs[edSlot].graine = Math.floor(Math.random() * 100000); edSave('graine'); buildEditor(); };
$('e-wild').onclick = () => { const c = customs[edSlot]; for (const f of CHAMPS) if (f.length > 1) { const hi = { taille: 1200, obstacles: 200, trafic: 30, largeur: 90 }[f[0]] ?? f[3]; c[f[0]] = Math.round((f[2] + Math.random() * (hi - f[2])) / f[4]) * f[4]; c[f[0]] = +c[f[0]].toFixed(2); } c.theme = Math.floor(Math.random() * THEMES.length); edSave(); buildEditor(); };
$('e-reset').onclick = () => { customs[edSlot] = defautCustom(edSlot); edSave(); buildEditor(); };
$('e-try').onclick = () => { edApply(); setup.track = NB_BASE + edSlot; buildSetup('race'); show('setup'); };
$('p-music').onclick = radioSkip;
$('rd-prev').onclick = () => radioStation(-1); $('rd-next').onclick = () => radioStation(1); $('rd-skip').onclick = radioSkip;
$('o-add').onclick = () => $('o-file').click();
$('o-file').onchange = async (e) => { const n = await music.addFiles(e.target.files); e.target.value = ''; persoInfo(); toast(n ? n + (n > 1 ? ' morceaux ajoutés' : ' morceau ajouté') : 'Aucun fichier audio reconnu'); if (n) { opts.radio = 'perso'; store.set('opts', opts); audio.initAudio(); music.setVolume(opts.volMus); music.stop(); music.play('perso'); buildOptions(); radioText(); } };
$('o-clear').onclick = async () => { await music.clearPerso(); persoInfo(); radioText(); };
for (const b of document.querySelectorAll('[data-back]')) b.onclick = () => { store.set('setup', setup); toMenu(); };
$('s-go').onclick = () => startGame(setupType);
$('g-prev').onclick = () => garageShow(selCar - 1);
$('g-next').onclick = () => garageShow(selCar + 1);
$('g-reset').onclick = () => { delete tuning[CARS[selCar].id]; store.set('tuning', tuning); garageShow(selCar); };
$('g-pick').onclick = () => {
  const def = CARS[selCar];
  if (!owned(def)) { if (!pay(def.prix)) return; eco.owned[def.id] = true; saveEco(); garageShow(selCar); gnote(def.nom + ' rejoint ton garage !'); return; }
  store.set('car', def.id); toMenu();
};
$('bpause').onclick = togglePause;
function toggleView() { opts.vue = opts.vue === 'int' ? 'ext' : 'int'; store.set('opts', opts); chaseSnap = true; }
$('bvue').onclick = toggleView;
$('p-resume').onclick = togglePause;
$('p-restart').onclick = () => { settleFree(); startGame(G.type); };
$('p-quit').onclick = () => { settleFree(); toMenu(); };
$('r-menu').onclick = toMenu;
$('r-again').onclick = () => startGame(G.type);

// touche Retour et mise en veille (application Android)
let backAt = 0;
window.__nnBack = () => {
  const now = performance.now(); if (now - backAt < 350) return true; backAt = now;
  if (OW.open) { closeMap(); return true; }
  if (mode === 'race' || mode === 'pause') { togglePause(); return true; }
  if (mode === 'count') return true;
  if (mode === 'finished') { toMenu(); return true; }
  if (!$('garage').hidden && !owned(CARS[selCar])) { toMenu(); return true; }
  if (!$('menu').hidden) return false; // au menu principal : l'application se ferme
  store.set('setup', setup); toMenu(); return true;
};
window.__nnPause = () => { if (mode === 'race') togglePause(); audio.engine(null); audio.skid(0); audio.scrape(0); audio.suspend(true); music.pauseAll(true); };
window.__nnResume = () => { audio.suspend(false); music.pauseAll(false); };

// ---------- mini-carte ----------
const mini = $('mini'), mg = mini.getContext('2d');
function drawMini() {
  if (isOpenWorld()) return;   // monde ouvert : radar circulaire dessiné à chaque image
  mg.clearRect(0, 0, 192, 192);
  mg.shadowBlur = 0;
  drawPath(mg, T, 192, 192, 16, 'rgba(0,0,0,0.55)', 14);
  const mp = drawPath(mg, T, 192, 192, 16, 'rgba(255,255,255,0.75)', 5);
  const dot = (c, col, r) => { mg.beginPath(); mg.arc(c.x * mp.sc + mp.ox, c.z * mp.sc + mp.oz, r, 0, 7); mg.fillStyle = col; mg.fill(); };
  for (const t of G.traffic) dot(t, '#ffd23f', 4);
  for (const c of cars) if (!c.isPlayer) dot(c, '#ff2bd0', 6);
  if (player) dot(player, '#19e6ff', 9);
}

// ---------- flammes d'échappement : deux cônes de gaz brûlants, cœur bleu-blanc et panache orangé, qui s'allongent avec le boost ----------
let flameGeo = null, flameMat = null;
function addFlames(vis) {
  if (!flameGeo) { flameGeo = new THREE.ConeGeometry(0.13, 1, 12, 6, true); flameGeo.rotateX(Math.PI / 2); flameGeo.translate(0, 0, 0.5); flameGeo.userData.keep = true;   // base à l'échappement, pointe vers l'arrière
    flameMat = new THREE.ShaderMaterial({ transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide, fog: false, uniforms: { time: { value: 0 } },
      vertexShader: 'uniform float time; varying float vL; varying vec3 vP; void main(){ vL = position.z; vec3 p = position; float w = sin(time*38.0 + p.z*9.0)*0.035*p.z; p.x += w; p.y += cos(time*31.0 + p.z*7.0)*0.035*p.z; vP = p; gl_Position = projectionMatrix*modelViewMatrix*vec4(p,1.); }',
      fragmentShader: `uniform float time; varying float vL; varying vec3 vP;
        float h(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
        float n(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f); return mix(mix(h(i),h(i+vec2(1,0)),f.x), mix(h(i+vec2(0,1)),h(i+vec2(1,1)),f.x), f.y); }
        void main(){ float a = atan(vP.y, vP.x); float fl = n(vec2(a*3.0, vL*6.0 - time*26.0)) * 0.7 + n(vec2(a*7.0, vL*14.0 - time*40.0)) * 0.3;
          float body = pow(1.0 - vL, 1.4) * (0.55 + 0.6*fl); float dia = 0.75 + 0.5*pow(abs(sin(vL*16.0 - time*3.0)), 6.0)*(1.0 - vL);   // disques de Mach
          vec3 col = mix(vec3(0.5,0.8,3.2), vec3(3.4,1.5,0.25), smoothstep(0.05, 0.6, vL)) * dia; col = mix(col, vec3(3.2,0.5,0.1), smoothstep(0.6, 1.0, vL));
          gl_FragColor = vec4(col * body, body);
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }` }); }
  vis.flames = [];
  const xs = vis.moto || vis.hover ? [0] : [-1, 1], hw = vis.half;
  for (const s of xs) { const m = new THREE.Mesh(flameGeo, flameMat); m.position.set(s * Math.min(0.26, hw * 0.3), (vis.hover || 0) + 0.46, vis.len + 0.02); m.visible = false; m.layers.set(1); m.renderOrder = 9; m.userData.len = 0; vis.root.add(m); vis.flames.push(m); }
}
function updateFlames(c, dt) {
  if (!c.vis.flames) return;
  const want = c.boosting ? (c.nitroT > 0 ? 3.4 : c.turboT > 0 ? 2.6 : 1.9) : 0;
  for (const m of c.vis.flames) { m.userData.len += (want - m.userData.len) * Math.min(1, (want ? 14 : 9) * dt); const l = m.userData.len; m.visible = l > 0.06; if (m.visible) m.scale.set(1 + l * 0.25, 1 + l * 0.25, l * (0.9 + Math.random() * 0.2)); }
}
// ---------- pictogrammes des objets (dessinés une fois, montrés à l'écran et au-dessus de la voiture qui tient l'objet) ----------
const ICONS = {};
function iconTex(it) {
  if (ICONS[it]) return ICONS[it];
  const cols = { turbo: '#ffb020', nitro: '#ff6a1f', missile: '#ff3a3a', triple: '#ff3a3a', huile: '#3a3d48', mine: '#c8102e', bouclier: '#19c8ff', eclair: '#ffd23f', aimant: '#ff2b7a', saut: '#20ffa0', onde: '#5fa8ff', fantome: '#cfd8ff', geant: '#b6ff2b', gel: '#9fe8ff', teleport: '#b45cff',
    bombe: '#ff5a1f', tornade: '#b8c4d8', feu: '#ff8a1f', drone: '#39d7ff', mini: '#ff4fd8', encre: '#6a4aff' };
  ICONS[it] = canvasTex(96, 96, (g) => {
    const C = cols[it] || '#fff'; g.clearRect(0, 0, 96, 96);
    g.fillStyle = 'rgba(8,7,20,0.86)'; g.beginPath(); g.arc(48, 48, 44, 0, 7); g.fill(); g.lineWidth = 5; g.strokeStyle = C; g.stroke();
    g.fillStyle = C; g.strokeStyle = C; g.lineWidth = 7; g.lineCap = 'round'; g.lineJoin = 'round';
    const P = (pts, fill = true) => { g.beginPath(); pts.forEach((p, i) => i ? g.lineTo(p[0], p[1]) : g.moveTo(p[0], p[1])); fill ? (g.closePath(), g.fill()) : g.stroke(); };
    const O = (x, y, r, fill = true) => { g.beginPath(); g.arc(x, y, r, 0, 7); fill ? g.fill() : g.stroke(); };
    const flame = () => P([[48, 16], [66, 44], [62, 68], [48, 80], [34, 68], [30, 44], [40, 50]]);
    const rocket = (x) => { P([[x, 18], [x + 9, 36], [x + 9, 62], [x - 9, 62], [x - 9, 36]]); P([[x - 9, 62], [x - 16, 76], [x + 16, 76], [x + 9, 62]]); };
    if (it === 'turbo') { P([[26, 66], [46, 30], [46, 66]], false); P([[50, 66], [70, 30], [70, 66]], false); }
    else if (it === 'nitro') { flame(); g.fillStyle = '#fff'; P([[48, 44], [56, 60], [48, 72], [40, 60]]); }
    else if (it === 'missile') rocket(48);
    else if (it === 'triple') { g.save(); g.translate(48, 48); g.scale(0.62, 0.62); g.translate(-48, -48); rocket(14); rocket(48); rocket(82); g.restore(); }
    else if (it === 'huile') { g.fillStyle = '#c8cdd8'; P([[48, 18], [68, 52], [60, 74], [48, 78], [36, 74], [28, 52]]); }
    else if (it === 'mine') { O(48, 50, 18); for (let i = 0; i < 8; i++) { const a = i * 0.785; P([[48 + Math.cos(a) * 16, 50 + Math.sin(a) * 16], [48 + Math.cos(a) * 30, 50 + Math.sin(a) * 30]], false); } }
    else if (it === 'bouclier') P([[48, 16], [72, 26], [70, 52], [48, 80], [26, 52], [24, 26]]);
    else if (it === 'eclair') P([[54, 14], [28, 52], [46, 52], [40, 82], [68, 40], [50, 40]]);
    else if (it === 'aimant') { g.lineWidth = 13; g.beginPath(); g.arc(48, 44, 19, Math.PI, 0); g.lineTo(67, 72); g.moveTo(29, 44); g.lineTo(29, 72); g.stroke(); }
    else if (it === 'saut') { P([[48, 16], [72, 46], [58, 46], [58, 66], [38, 66], [38, 46], [24, 46]]); P([[30, 78], [66, 78]], false); }
    else if (it === 'onde') { g.lineWidth = 5; O(48, 48, 8); O(48, 48, 18, false); O(48, 48, 29, false); }
    else if (it === 'fantome') { g.beginPath(); g.arc(48, 42, 22, Math.PI, 0); g.lineTo(70, 76); g.lineTo(59, 66); g.lineTo(48, 76); g.lineTo(37, 66); g.lineTo(26, 76); g.closePath(); g.fill(); g.fillStyle = '#08071a'; O(40, 42, 5); O(56, 42, 5); }
    else if (it === 'geant') { P([[48, 14], [76, 46], [60, 46], [60, 60], [36, 60], [36, 46], [20, 46]]); P([[36, 66], [60, 66], [60, 80], [36, 80]]); }
    else if (it === 'gel') { g.lineWidth = 5; for (let i = 0; i < 3; i++) { const a = i * 1.047; P([[48 - Math.cos(a) * 30, 48 - Math.sin(a) * 30], [48 + Math.cos(a) * 30, 48 + Math.sin(a) * 30]], false); } O(48, 48, 6); }
    else if (it === 'teleport') { g.lineWidth = 5; g.beginPath(); g.ellipse(48, 30, 22, 8, 0, 0, 7); g.stroke(); g.beginPath(); g.ellipse(48, 68, 22, 8, 0, 0, 7); g.stroke(); P([[48, 36], [48, 58]], false); P([[40, 52], [48, 62], [56, 52]], false); }
    else if (it === 'bombe') { O(46, 54, 22); g.lineWidth = 5; P([[58, 36], [68, 24]], false); g.fillStyle = '#ffd23f'; O(70, 21, 6); }
    else if (it === 'tornade') { g.lineWidth = 6; for (let i = 0; i < 5; i++) { g.beginPath(); g.ellipse(48 + (i % 2 ? 3 : -3), 24 + i * 12, 26 - i * 5, 5, 0, 0, 7); g.stroke(); } }
    else if (it === 'feu') { flame(); P([[20, 80], [76, 80]], false); }
    else if (it === 'drone') { g.lineWidth = 5; P([[26, 30], [70, 66]], false); P([[70, 30], [26, 66]], false); O(26, 30, 8, false); O(70, 30, 8, false); O(26, 66, 8, false); O(70, 66, 8, false); P([[40, 42], [56, 42], [56, 54], [40, 54]]); }
    else if (it === 'mini') { g.lineWidth = 6; P([[18, 18], [36, 36]], false); P([[78, 18], [60, 36]], false); P([[18, 78], [36, 60]], false); P([[78, 78], [60, 60]], false); P([[40, 40], [56, 40], [56, 56], [40, 56]]); }
    else if (it === 'encre') { O(48, 48, 17); for (let i = 0; i < 7; i++) { const a = i * 0.9 + 0.3; O(48 + Math.cos(a) * 25, 48 + Math.sin(a) * 25, 5 + (i % 3) * 2); } }
  });
  return ICONS[it];
}
// ---------- ambiance : éclaboussures de pluie au sol, braises du volcan ----------
function ambientFx(dt, focus) {
  if (!focus || mode === 'pause' || !world || !world.theme) return;
  const th = world.theme, fwd = camera.getWorldDirection(sunW);
  if (world.rain && world.rain.visible && th.rain === true) { const n = th.orage ? 7 : 2;
    for (let i = 0; i < n; i++) { const d = 4 + Math.random() * 30, a = (Math.random() - 0.5) * 1.6, x = camera.position.x + (fwd.x * Math.cos(a) - fwd.z * Math.sin(a)) * d, z = camera.position.z + (fwd.z * Math.cos(a) + fwd.x * Math.sin(a)) * d; fx.splash(x, 0.05, z, 0, 0, 0.45); } }
  if (th.feuille && Math.random() < 0.7) { const d = 4 + Math.random() * 40, a = (Math.random() - 0.5) * 2, x = camera.position.x + (fwd.x * Math.cos(a) - fwd.z * Math.sin(a)) * d, z = camera.position.z + (fwd.z * Math.cos(a) + fwd.x * Math.sin(a)) * d, k = Math.random(); fx.leaf(x, 2 + Math.random() * 7, z, 0.9 - 0.3 * k, 0.25 + 0.4 * k, 0.05); }
  if (th.braises) for (let i = 0; i < 3; i++) { const d = 5 + Math.random() * 45, a = (Math.random() - 0.5) * 2, x = camera.position.x + (fwd.x * Math.cos(a) - fwd.z * Math.sin(a)) * d, z = camera.position.z + (fwd.z * Math.cos(a) + fwd.x * Math.sin(a)) * d; fx.ember(x, Math.random() * 7, z, 3, 4, 1); }
  if (flameMat) flameMat.uniforms.time.value = time;
}

// ---------- orage : éclairs, foudre, tonnerre, pluie battante ----------
const storm = { t: 2, flash: 0, bolt: null };
function strikeBolt() {
  if (!storm.bolt) { const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(90 * 6), 3));
    storm.bolt = new THREE.LineSegments(g, new THREE.LineBasicMaterial({ color: new THREE.Color(5, 5.5, 7), fog: false, depthWrite: false })); storm.bolt.frustumCulled = false; storm.bolt.layers.set(1); scene.add(storm.bolt); }
  // la foudre tombe plutôt devant le joueur, entre 200 m et 1,1 km
  const fwd = camera.getWorldDirection(sunW), a = Math.atan2(fwd.x, fwd.z) + (Math.random() - 0.5) * 2.2, dist = 200 + Math.random() * 900;
  const p = storm.bolt.geometry.attributes.position.array; let n = 0, x = camera.position.x + Math.sin(a) * dist, z = camera.position.z + Math.cos(a) * dist, y = 420;
  const seg = (x0, y0, z0, x1, y1, z1) => { if (n >= 90) return; p.set([x0, y0, z0, x1, y1, z1], n * 6); n++; };
  while (y > 0 && n < 60) { const nx = x + (Math.random() - 0.5) * 34, nz = z + (Math.random() - 0.5) * 34, ny = y - 12 - Math.random() * 26; seg(x, y, z, nx, Math.max(0, ny), nz);
    if (Math.random() < 0.22) { let bx = nx, by = ny, bz = nz, dx = (Math.random() - 0.5) * 50; for (let k = 0; k < 4 && by > 20; k++) { const ex = bx + dx + (Math.random() - 0.5) * 20, ey = by - 14 - Math.random() * 18, ez = bz + (Math.random() - 0.5) * 30; seg(bx, by, bz, ex, ey, ez); bx = ex; by = ey; bz = ez; } }
    x = nx; y = ny; z = nz; }
  for (let i = n * 6; i < p.length; i++) p[i] = 0;
  storm.bolt.geometry.attributes.position.needsUpdate = true; storm.flash = 0.4 + Math.random() * 0.35; audio.thunder(dist);
}
function stepStorm(dt) {
  const on = world && world.theme && world.theme.orage && mode !== 'loading';
  const pl = world && world.theme && world.theme.rain === true && (mode === 'race' || mode === 'count') ? (world.theme.orage ? 1 : 0.55) : 0;
  audio.rain(pl);
  audio.wind(world && world.theme && world.theme.vent && (mode === 'race' || mode === 'count') ? 1 : 0);
  if (!on) { if (renderer.toneMappingExposure !== 0.95) renderer.toneMappingExposure = 0.95; if (storm.bolt) storm.bolt.visible = false; storm.flash = 0; return; }
  if (mode === 'pause') return;
  storm.t -= dt; if (storm.t <= 0) { storm.t = 2 + Math.random() * 7; strikeBolt(); }
  if (storm.flash > 0) { storm.flash -= dt; const k = storm.flash > 0 ? (0.45 + 0.55 * Math.abs(Math.sin(storm.flash * 55))) * Math.min(1, storm.flash * 5) : 0;
    renderer.toneMappingExposure = 0.95 + k * 2.6; storm.bolt.visible = storm.flash > 0.1 && Math.sin(storm.flash * 90) > -0.4; }
}

// ---------- boucle ----------
let time = 0, autoPilot = false;   // autoPilot : le joueur est conduit par l'ordinateur (tests)
const sunV = new THREE.Vector3(), sunW = new THREE.Vector3();
function simulate(dt) {
  raceTime += dt;
  for (const c of cars) {
    if (c.out) continue;
    const inp = (c.isPlayer && mode === 'race' && !autoPilot) ? playerInput() : aiInput(c, dt);
    if (G.type === 'items') { if (inp.use && !c.prevUse) useItem(c); c.prevUse = !!inp.use; }
    stepCar(c, inp, dt);
    c.inp = inp;
  }
  collide(G.type === 'elim' ? cars.filter(c => !c.out) : cars);
  if (G.type === 'items') stepItems(dt);
  if (G.type === 'elim' && mode === 'race') stepElim(dt);
  if (G.traffic.length) stepTraffic(dt);
  if (G.obst.length) stepObstacles(dt);
  if (G.puddles.length) stepPuddles(dt);
  // aspiration : collé derrière une voiture, on est tiré par son sillage
  for (const c of cars) { if (c.out || c.y > 0.3 || c.v < 25) continue;
    for (const o of cars) { if (o === c || o.out) continue; const dx = o.x - c.x, dz = o.z - c.z, f = -Math.sin(c.h) * dx - Math.cos(c.h) * dz, l = Math.cos(c.h) * dx - Math.sin(c.h) * dz;
      if (f > 3.5 && f < 15 && Math.abs(l) < 1.5 && o.v > 20) { if (c.v < c.phys.vmax * 1.08) c.v += 4.5 * dt; if (c.isPlayer) { c.aspi = 0.3; if (Math.random() < 0.3) fx.dust(c.x - Math.sin(c.h) * 3 + (Math.random() - 0.5) * 2, 0.9, c.z - Math.cos(c.h) * 3, 0, 0, 0, 0.5); } break; } } }
  if (player && player.aspi > 0) { player.aspi -= dt; if (flashT <= 0.5 && mode === 'race') flash('Aspiration'); }
  if (player && mode === 'race') driftScore(player, dt);
}
// dérapages du joueur : les points montent tant que la voiture glisse, sont encaissés à la fin de la glissade et perdus contre un mur
function driftScore(p, dt) {
  const D = G.dr;
  if ((p.drifting || Math.abs(p.u) > 3.5) && Math.abs(p.v) > 9 && p.y < 0.05 && p.spinT <= 0) { D.cur += (p.drifting ? Math.abs(p.driftA) * Math.abs(p.v) * 3.2 : Math.abs(p.u) * 5) * dt; D.hold = 1.1; }
  else if (D.cur > 0) { D.hold -= dt; if (D.hold <= 0) { if (D.cur >= 50) { D.total += D.cur; flash('Dérapage +' + Math.round(D.cur)); } D.cur = 0; } }
  if (p.onWall && D.cur > 0) { if (D.cur >= 50) flash('Dérapage perdu'); D.cur = 0; }
  // mur du son
  const sp = Math.abs(p.v);
  if (sp > 343 && !G.sonic) { G.sonic = true; flash('Mur du son franchi !'); voix('son', 30); audio.boom(1.2); fx.burst(p.x, 1, p.z, 3, 3, 3.4, 90, 40); p.bump = 1; } else if (sp < 300) G.sonic = false;
}
// moteur du joueur et de l'adversaire le plus proche
const sonDe = (def) => def.son || (def.moto ? 'moto' : 'v12');
function engineSound(thr) {
  const p = player; let near = null, bd = 50 * 50;
  for (const c of cars) { if (c === p || c.out) continue; const d = (c.x - p.x) ** 2 + (c.z - p.z) ** 2; if (d < bd) { bd = d; near = c; } }
  let r = null;
  if (near) { const d = Math.sqrt(bd) || 1, [avx, avz] = velOf(p), [bvx, bvz] = velOf(near); r = { type: sonDe(near.def), ratio: clamp(Math.abs(near.v) / near.phys.vmax, 0, 1.1), dist: d, rel: -((bvx - avx) * (near.x - p.x) + (bvz - avz) * (near.z - p.z)) / d, pan: clamp((Math.cos(p.h) * (near.x - p.x) - Math.sin(p.h) * (near.z - p.z)) / 12, -1, 1) }; }
  audio.engine({ v: p.v, vmax: p.phys.vmax, thr, boosting: p.boosting, nitro: p.nitroT > 0, air: p.y > 0.05, type: sonDe(p.def), sur: p.def.sur || 0 }, r);
}
// à très haute vitesse, la simulation est découpée en petits pas pour ne traverser ni les murs ni les obstacles
function simSteps(dt, fn) {
  // Limiter la distance relative parcourue entre deux tests de contact.
  let speed = 0, radius = 0.95;
  for (const c of cars) {
    speed = Math.max(speed, c.v*c.v + c.u*c.u);
    radius = Math.min(radius, Math.max(0.45, c.vis.half*0.95) * (c.scale || 1));
  }
  for (const t of G.traffic || []) speed = Math.max(speed, t.v*t.v);
  const n = clamp(Math.ceil(Math.max(dt*60, Math.sqrt(speed)*dt/radius)), 1, 48);
  for (let i = 0; i < n; i++) fn(dt / n);
}
// fumée, flammes, eau, poussière et étincelles produites par un véhicule
function emit(c, dt) {
  const d2 = camera.position.distanceToSquared(c.vis.root.position);
  if (d2 > 160 * 160) return;
  const near = d2 < 75 * 75;
  const sh = Math.sin(c.h + c.driftA), ch = Math.cos(c.h + c.driftA), len = c.vis.len, hw = c.vis.half;
  const rx = c.x + sh * (len + 0.1), rz = c.z + ch * (len + 0.1), vx = -sh * c.v, vz = -ch * c.v, y = c.y;
  const side = (s, back) => [c.x + sh * back + ch * s, c.z + ch * back - sh * s];
  const sp = Math.abs(c.v), gas = c.inp ? (c.inp.gas || 0) : 0, load = c.boosting ? 1 : gas, S = G.soil;
  if (c.boosting) {
    for (let k = 0; k < 2; k++) { const [ex, ez] = side((k ? 1 : -1) * Math.min(0.24, hw * 0.3), len + 0.15); fx.flame(ex, y + 0.47, ez, vx * 0.55 + sh * 9, c.vy, vz * 0.55 + ch * 9, 1.5, c.turboT > 0 ? 1 : 0); }
    if (Math.random() < 0.3) fx.smoke(rx, y + 0.5, rz, vx * 0.4 + sh * 3, 1, vz * 0.4 + ch * 3, 0.9, 0.16, 0.7);
  } else if (c.def.flammes && load > 0.8 && sp > 6 && Math.random() < 0.45) fx.flame(rx, y + 0.42, rz, vx * 0.6 + sh * 5, 0.3, vz * 0.6 + ch * 5, 0.75, Math.random() < 0.35 ? 1 : 0);   // moteur suralimenté : l'échappement crache
  const gear = Math.min(5, Math.floor(clamp(sp / c.phys.vmax, 0, 1) * 6));
  if (gear > c.gear && gas > 0.5) for (let k = 0; k < 5; k++) fx.flame(rx, y + 0.47, rz, vx * 0.6 + sh * 6, 0, vz * 0.6 + ch * 6, 1.1); // détonation au passage de rapport
  c.gear = gear;
  // lever de pied à haut régime : l'essence imbrûlée s'enflamme dans l'échappement
  if (c.gasPrev > 0.6 && load < 0.1 && sp > 22) { c.popN = c.def.flammes ? 4 : 2; c.popT = 0.04; }
  c.gasPrev = load;
  if (c.popN > 0) { c.popT -= dt; if (c.popT <= 0) { c.popN--; c.popT = 0.08 + Math.random() * 0.14; for (let k = 0; k < 4; k++) fx.flame(rx, y + 0.45, rz, vx * 0.6 + sh * 7, 0.4, vz * 0.6 + ch * 7, 1.15); } }
  // gaz d'échappement : bouffées régulières au ralenti, panache plus dense et plus sombre à l'accélération
  if (near && !c.fly && y < 0.3 && sp < 32) { c.exhT -= dt; if (c.exhT <= 0) { c.exhT = load > 0.5 ? 0.045 : 0.15; fx.exhaust(rx, y + 0.42, rz, vx * 0.5 + sh * (1.5 + load * 3), 0.2, vz * 0.5 + ch * (1.5 + load * 3), load > 0.5 ? 0.6 : 0, 1 + load * 0.6); } }
  let spin = false;
  if (y < 0.05) {
    // dérapage : épais panache blanc aux roues arrière et traces de gomme au sol
    if (c.drifting && !c.fly) { const lv = c.driftT > 2.2 ? 3 : c.driftT > 1.2 ? 2 : c.driftT > 0.5 ? 1 : 0, col = [[4, 3, 1.2], [0.4, 1.2, 4.5], [4.5, 1.7, 0.3], [3.6, 0.5, 4.5]][lv];
      for (const s of [-1, 1]) { const [wx, wz] = side(s * hw * 0.82, len * 0.6); fx.tyre(wx, 0.25, wz, vx * 0.22, 0.8, vz * 0.22, 1.5, 0.46); if (near && Math.random() < 0.5) fx.tyre(wx, 0.2, wz, vx * 0.3, 0.5, vz * 0.3, 1.0, 0.36);
        for (let k = 0; k < 1 + lv; k++) fx.sparkC(wx, 0.12, wz, vx * 0.45, 1.5, vz * 0.45, col[0], col[1], col[2]); } }
    else if ((c.slip > 0.6 || Math.abs(c.u) > 1.6 || c.spinT > 0) && sp > 8) for (const s of [-1, 1]) { const [wx, wz] = side(s * hw * 0.82, len * 0.6); fx.tyre(wx, 0.2, wz, vx * 0.25, 0.5, vz * 0.25, 1.0, 0.3); }
    else if (c.braking && sp > 24 && Math.random() < 0.4) { const [wx, wz] = side((Math.random() < 0.5 ? -1 : 1) * hw * 0.82, len * (Math.random() < 0.6 ? -0.6 : 0.6)); fx.tyre(wx, 0.2, wz, vx * 0.3, 0.3, vz * 0.3, 0.7, 0.22); }
    // départ arrêté pleins gaz : les roues motrices patinent et fument
    else if (!c.fly && gas > 0.7 && sp > 0.4 && sp < 12 && c.phys.accel > 13.5 && !c.offroad) { spin = true; for (const s of (c.vis.moto ? [0] : [-1, 1])) { const [wx, wz] = side(s * hw * 0.82, len * 0.6); fx.tyre(wx, 0.2, wz, sh * 2.5, 0.5, ch * 2.5, 1.0 + Math.min(1, c.phys.accel / 30), 0.34); } }
    // hors de la route : terre et brins arrachés, paille dans les champs de blé
    // traversée d'un lac : gerbes de chaque côté, vague d'étrave, l'objectif se mouille
    if (c.water > 0.05 && sp > 2.5) { const sy = c.water - Math.max(0, c.water - 0.7), pw = Math.min(1.4, sp / 18 + c.water * 0.5);
      for (const s2 of [-1, 1]) { const [wx, wz] = side(s2 * hw * 0.95, -len * 0.2); fx.splash(wx, sy, wz, vx * 0.5 - ch * s2 * 2.5, vz * 0.5 + sh * s2 * 2.5, pw); }
      if (Math.random() < 0.25 * pw) fx.plouf(c.x - sh * len * 0.7, c.z - ch * len * 0.7, vx, vz, pw * 0.6, hw);
      if (c.isPlayer) { G.lens = Math.max(G.lens, 0.25 * pw); if (Math.random() < dt * 3 * pw) audio.splash(pw * 0.7); } }
    if (c.offroad && sp > 5 && !(c.water > 0.05)) {
      const lum = world.day ? 1 : 0.45; c.wheat = world.bend && world.fieldAt ? world.fieldAt(c.x, c.z) : 0;
      if (Math.random() < 0.65) fx.dirt(rx, 0.3, rz, vx * 0.3, 1.1, vz * 0.3, 1.1 + sp / 40, S[0], S[1], S[2], 0.24);
      if (world.bend) {
        // les roues arrachent l'herbe : brins verts projetés derrière chaque roue, mottes de terre ; beaucoup plus en patinant ou en dérapant
        const rage = (c.drifting || c.slip > 1.2 || Math.abs(c.u) > 2.5 || (gas > 0.7 && sp < 18)) ? 1 : 0, rough = Math.min(1, sp / 40);
        const nb = (c.wheat > 0.5 ? 3 : 2) + rage * 5 + Math.round(rough * 2);
        for (let k = 0; k < nb; k++) { const s2 = Math.random() < 0.5 ? -1 : 1, [bx, bz] = side(s2 * hw * 0.85, len * (0.5 + Math.random() * 0.2)), up = 2 + Math.random() * (3 + rage * 4), spread = 1.5 + rage * 3;
          const ex = vx * (0.25 + Math.random() * 0.3) + (Math.random() - 0.5) * spread + ch * s2 * rage * 2, ez = vz * (0.25 + Math.random() * 0.3) + (Math.random() - 0.5) * spread - sh * s2 * rage * 2;
          if (c.wheat > 0.5 && Math.random() < 0.6) fx.bits(bx, 0.3 + Math.random() * 0.6, bz, ex, up, ez, 0.78 * lum, 0.62 * lum, 0.24 * lum, 0.1 + Math.random() * 0.05, 8);   // paille
          else { const gk = 0.7 + Math.random() * 0.6; fx.bits(bx, 0.15, bz, ex, up, ez, 0.16 * gk * lum, 0.40 * gk * lum, 0.09 * gk * lum, 0.07 + Math.random() * 0.07, 9); }     // brins d'herbe
          if (Math.random() < 0.25 + rage * 0.35) fx.bits(bx, 0.12, bz, ex * 0.8, up * 0.7, ez * 0.8, 0.30 * lum, 0.22 * lum, 0.14 * lum, 0.09 + Math.random() * 0.08, 18);   // motte de terre
        }
        if (rage && Math.random() < 0.5) { const s2 = Math.random() < 0.5 ? -1 : 1, [bx, bz] = side(s2 * hw * 0.85, len * 0.6); fx.dirt(bx, 0.2, bz, vx * 0.2 + (Math.random() - 0.5) * 2, 1.4, vz * 0.2 + (Math.random() - 0.5) * 2, 1.2 + sp / 30, S[0], S[1], S[2], 0.3); }   // poussière de terre retournée
      }
    } else {
      c.wheat = 0;
      if (T && !T.libre && G.soilKind >= 0 && sp > 14) {
        // roues au ras du bord : le bas-côté vole ; sur le sable et la neige, la piste elle-même poudroie
        if (Math.abs(c.lat) > T.half - hw - 1.25 && Math.random() < 0.55) { const [wx, wz] = side(Math.sign(c.lat) * hw * 0.85, len * 0.55); fx.dirt(wx, 0.2, wz, vx * 0.35, 0.9, vz * 0.35, 0.9 + sp / 60, S[0], S[1], S[2], 0.22);
          if (Math.random() < 0.4) fx.bits(wx, 0.15, wz, vx * 0.5, 2, vz * 0.5, S[0] * 0.7, S[1] * 0.7, S[2] * 0.7, 0.08); }
        else if (G.soilKind >= 1 && sp > 24 && near && Math.random() < 0.16) fx.dirt(rx, 0.25, rz, vx * 0.3, 0.7, vz * 0.3, 1 + sp / 50, S[0], S[1], S[2], 0.1);
      }
    }
  }
  // gerbes d'eau derrière les roues sur route mouillée, beaucoup plus hautes dans une flaque
  const wet = c.vis.wet ?? 0;
  if (c.pud && y < 0.05 && sp > 6) { const amt = Math.min(1.6, 0.6 + sp / 40);
    for (const s of (c.vis.moto ? [0] : [-1, 1])) { const [wx, wz] = side(s * hw * 0.85, len * 0.62); fx.splash(wx, 0.15, wz, vx, vz, amt); fx.drop(wx, 0.15, wz, vx * 0.25 + ch * s * (2 + Math.random() * 4), 2 + Math.random() * 4, vz * 0.25 - sh * s * (2 + Math.random() * 4)); } }
  else if (wet > 0.3 && y < 0.05 && sp > 12) { const n = sp > 40 ? 2 : 1, amt = Math.min(1.4, sp / 45) * wet;
    for (let k = 0; k < n; k++) for (const s of (c.vis.moto ? [0] : [-1, 1])) { const [wx, wz] = side(s * hw * 0.85, len * 0.62); fx.splash(wx, 0.15, wz, vx, vz, amt); } }
  // traces de gomme ; en dérapage, chaque pneu laisse trois griffures parallèles
  if (y < 0.05 && (sp > 6 || spin) && !c.fly && (spin || c.drifting || c.slip > 2.5 || Math.abs(c.u) > 4 || (c.braking && sp > 22))) { const m = c.vis.moto, gr = c.drifting && !m;
    for (let k = 0; k < (m ? 1 : 2); k++) { const [wx, wz] = side(m ? 0 : (k ? 1 : -1) * hw * 0.8, len * 0.6);
      if (gr) for (let q = 0; q < 3; q++) { const o = (q - 1) * 0.1; c.sk[k * 3 + q] = skids.mark(c.sk[k * 3 + q], wx + ch * o, wz - sh * o, 0.06); }
      else { c.sk[k * 3] = skids.mark(c.sk[k * 3], wx, wz, m ? 0.15 : 0.26); c.sk[k * 3 + 1] = c.sk[k * 3 + 2] = null; } } } else c.sk.fill(null);
  // propulseurs des voitures volantes : souffle bleu vers le sol
  if (c.fly && c.vis.jets) for (const j of c.vis.jets) if (Math.random() < 0.5) { const jx = c.x + ch * j[0] - sh * -j[2], jz = c.z - sh * j[0] - ch * -j[2]; fx.flame(jx, y + 0.3, jz, vx * 0.5, -5, vz * 0.5, 0.9, 1); }
  updateFlames(c, dt);
  if (c.landed) { for (let k = 0; k < 8; k++) fx.smoke(c.x + (Math.random() - 0.5) * 2, 0.3, c.z + (Math.random() - 0.5) * 2, vx * 0.2, 1.5, vz * 0.2, 1.6, 0.3, 1.1); for (let k = 0; k < Math.min(12, c.landed); k++) fx.spark(c.x, 0.3, c.z, vx * 0.4, 2, vz * 0.4);
    if (c.isPlayer) { c.bump = Math.max(c.bump || 0, Math.min(1, c.landed / 22)); audio.thud(c.landed / 30); } c.landed = 0; }
  if (c.onWall && sp > 4 && c.wx !== undefined) {
    const k = Math.min(1, sp / 45), n = 1 + Math.floor(k * 5);   // le contact se fait sur toute la longueur du flanc
    for (let q = 0; q < n; q++) { const f = Math.random() * 2 - 1, px = c.wx + sh * len * f, pz = c.wz + ch * len * f, h = 0.3 + Math.random() * 0.4;
      if (Math.random() < 0.35) fx.ember(px, h, pz, vx * 0.75, 1.5, vz * 0.75); else fx.spark(px, h, pz, vx * 0.6, 1, vz * 0.6); }
    if (Math.random() < 0.25 + k * 0.5) fx.dust(c.wx, 0.4, c.wz, vx * 0.3, 0.8, vz * 0.3, 0.8 + k);
    if (sp > 30 && Math.random() < 0.3) fx.flame(c.wx, 0.45, c.wz, vx * 0.5, 0.5, vz * 0.5, 0.9);
    c.scr = scratches.markWall(c.scr, c.wx, c.wz);
    if (c.isPlayer) c.bump = Math.max(c.bump || 0, 0.12 + k * 0.2);
  } else c.scr = null;
  // après un gros choc, le moteur fume un moment (de plus en plus noir si les chocs s'enchaînent)
  if (c.dmg > 0) { c.dmg = Math.max(0, c.dmg - dt * 0.1);
    if (c.dmg > 0.8 && Math.random() < 0.4 * Math.min(1, c.dmg - 0.5)) fx.exhaust(c.x - sh * len * 0.65, y + 0.85, c.z - ch * len * 0.65, vx * 0.7, 1.4, vz * 0.7, c.dmg > 1.7 ? 1 : 0.35, 2.4); }
  if (c.rubT > 0) c.rubT -= dt;
}
function syncVisuals(dt) {
  for (const c of cars) {
    if (c.out) continue;
    let gy = 0, gp = 0, gr = 0;
    if (G.solid) { const h = c.h, fx_ = -Math.sin(h), fz_ = -Math.cos(h), hw = Math.max(0.8, c.vis.half);
      gy = groundAt(c.x, c.z, c.idx); c.water = world.lakeDepth ? world.lakeDepth(c.x, c.z) : 0; if (c.water > 0.7) gy += c.water - 0.7; /* dans un lac : on s'enfonce jusqu'à mi-portière au plus */ const f = groundAt(c.x + fx_ * 1.6, c.z + fz_ * 1.6, c.idx), bk = groundAt(c.x - fx_ * 1.6, c.z - fz_ * 1.6, c.idx);
      const rt = groundAt(c.x - fz_ * hw, c.z + fx_ * hw, c.idx), lf = groundAt(c.x + fz_ * hw, c.z - fx_ * hw, c.idx);
      gp = Math.atan2(f - bk, 3.2); gr = Math.atan2(rt - lf, hw * 2); }
    c.gY = gy; c.gPitch = (c.gPitch || 0) + (gp - (c.gPitch || 0)) * Math.min(1, dt * 10); c.gRoll = (c.gRoll || 0) + (gr - (c.gRoll || 0)) * Math.min(1, dt * 10);
    c.vis.root.position.set(c.x, c.y + gy, c.z); c.vis.root.rotation.set(c.pitch + c.gPitch, c.h + c.spinA + c.driftA, c.gRoll);
    if (c.vis.root.scale.x !== c.scale) c.vis.root.scale.setScalar(c.scale);
    setGhost(c.vis, c.ghostT > 0);
    if (G.type === 'items') { if (c.item && !c.vis.itemSp) { c.vis.itemSp = new THREE.Sprite(new THREE.SpriteMaterial({ transparent: true, depthWrite: false })); c.vis.itemSp.layers.set(1); c.vis.root.add(c.vis.itemSp); }
      if (c.vis.itemSp) { c.vis.itemSp.visible = !!c.item; if (c.item) { c.vis.itemSp.material.map = iconTex(c.item); const k = (1.1 + Math.sin(time * 5) * 0.06) / c.scale; c.vis.itemSp.scale.set(k, k, 1); c.vis.itemSp.position.y = (c.vis.moto ? 2.3 : 2.0) + Math.sin(time * 3) * 0.08; } } }
    setLod(c.vis, c !== player && c !== gCar && camera.position.distanceToSquared(c.vis.root.position) > 42 * 42);
    animateCar(c.vis, dt, c.v, c.steer, c.yaw * Math.abs(c.v), c.lon, c.braking, time);
    // de jour, l'ombre s'étire à l'opposé du soleil
    // phares visibles seulement de face, feux arrière seulement de dos
    if (c.vis.heads) { const dx = camera.position.x - c.x, dz = camera.position.z - c.z, dl = Math.hypot(dx, dz) || 1, f = (-Math.sin(c.h) * dx - Math.cos(c.h) * dz) / dl;
      for (const hd of c.vis.heads) hd.material.opacity *= clamp(f * 2 + 0.2, 0, 1); for (const g of c.vis.glows) g.material.opacity *= clamp(-f * 2 + 0.4, 0, 1); }
    if (world.sun && c.vis.shadow) { const sx = -world.sun[0] * 1.1, sz = -world.sun[1] * 1.1, ch = Math.cos(c.h), sh = Math.sin(c.h); c.vis.shadow.position.set(sx * ch - sz * sh, 0.015 - c.y, sx * sh + sz * ch); }
    fx.setGround(c.gY || 0); emit(c, dt); fx.setGround(0);
  }
}
let last = performance.now(), hudT = 0, fpsAcc = 0, fpsN = 0, good = 0;
function frame(now) {
  requestAnimationFrame(frame);
  const dt = Math.min(0.05, (now - last) / 1000); last = now;
  if (dt <= 0) return;
  time += dt;
  if (mode === 'loading' || !world) return;
  pollPad(dt);
  let blur = 0, focus = player || cars[0];
  const lamps = world.road?.material.uniforms.lamps?.value;
  if (lamps) {
    if (focus && !world.day && mode !== 'garage')
      lamps.set(focus.x, focus.z, -Math.sin(focus.h), -Math.cos(focus.h));
    else lamps.set(0,0,0,0);
  }
  if (mode === 'menu') {
    simSteps(dt, simulate); syncVisuals(dt);
    const lead = cars[0];
    demoAng += dt * 0.12;
    if (chaseSnap) { camH = lead.h; chaseSnap = false; }
    camH += wrap(lead.h - camH) * (1 - Math.exp(-3 * dt));
    orbitCam(lead, camH + Math.sin(demoAng) * 0.9 + 0.35, 7.5, 1.9 + Math.sin(demoAng * 0.7) * 0.5, 0);
    blur = 0.3;
  } else if (mode === 'garage') {
    if (!garageDrag) garageAng += dt * 0.25;
    syncVisuals(dt);
    orbitCam(gCar, garageAng + gCar.h, gCar.vis.moto ? 4.2 : 5.8, 1.6, gCar.vis.moto ? 0.9 : 1.3);
    focus = gCar;
  } else if (mode === 'count') {
    countT -= dt;
    const n = Math.ceil(countT);
    if (n !== countN && n >= 0) { countN = n; $('count').textContent = n > 0 ? n : 'GO !'; if (n === 0 && G.ev) voix('go', 2); audio.beep(n > 0 ? 440 : 880, n > 0 ? 0.12 : 0.4); }
    if (n > 3) $('count').textContent = '';
    syncVisuals(dt);
    if (G.type === 'foot') { syncBall(dt); ballCam(player, dt, chaseSnap); } else chaseCam(player, dt, chaseSnap);
    chaseSnap = false;
    if (countT <= 0) { mode = 'race'; raceTime = 0; setTimeout(() => { $('count').hidden = true; }, 700); }
    engineSound(playerInput().gas);
  } else if (mode === 'race' || mode === 'finished') {
    const pIdx = player.idx;
    if (G.type === 'foot') { if (mode === 'race') simSteps(dt, stepFoot); } else simSteps(dt, simulate);
    syncVisuals(dt);
    stepActs(dt, pIdx);
    if (isOpenWorld()) { stepEvent(dt); stepTags(); OW.routeT -= dt;
      { let near = null; if (!G.ev) for (const a of OW.acts) if (a.type === 'course' && Math.hypot(a.x - player.x, a.z - player.z) < 45) { near = a; break; }
        if (near !== OW.evNear) { OW.evNear = near; const b = $('bevent'); b.hidden = !near; if (near) { b.innerHTML = 'LANCER<small>' + near.nom + '</small>'; voix('epreuve', 45); } } } if (OW.wp && OW.routeT <= 0) { OW.routeT = 0.4; computeRoute(); }
      stepFestival(dt);
      OW.radT = (OW.radT || 0) - dt; if (OW.radT <= 0) { OW.radT = Q.lite ? 1 / 15 : 1 / 30; drawRadar(mg, 192, world, { player, range: 300 + clamp(Math.abs(player.v) * 2.2, 0, 260), route: OW.route, acts: OW.acts, traffic: G.traffic, wp: OW.wp }); } }
    if (mode !== 'race') { demoAng += dt * 0.3; orbitCam(player, player.h + Math.PI + Math.sin(demoAng) * 0.8, 7, 2.0, 0); }
    else if (G.type === 'foot') { ballCam(player, dt, chaseSnap); chaseSnap = false; }
    else chaseCam(player, dt, false);
    if (G.line) { G.line.mesh.visible = opts.ligne && mode === 'race'; if (G.line.mesh.visible) G.line.update(player); }
    blur = G.type === 'foot' ? clamp(player.v / 120, 0, 0.5) : clamp(player.v / 80, 0, 1) + (player.boosting ? 0.3 : 0);
    if (mode === 'race') engineSound(player.boosting ? 1 : player.inp ? (player.inp.gas || 0) : 0); else audio.engine(null);
    audio.scrape(mode === 'race' ? Math.max(player.onWall && Math.abs(player.v) > 4 ? 0.25 + Math.abs(player.v) / 60 : 0, player.rubT > 0 ? 0.55 : 0) : 0);
    audio.skid(mode === 'race' && player.y < 0.05 && Math.abs(player.v) > 6 ? (player.drifting ? 0.5 + Math.abs(player.driftA) : clamp((player.slip - 1.5) / 8, 0, 0.7)) : 0);
    hudT -= dt;
    $('h-kmh').textContent = Math.round(Math.abs(player.v) * 3.6); tachoUpdate(player, dt);
    $('h-boost').style.transform = 'scaleX(' + (player.turboT > 0 ? 1 : player.boost / 100).toFixed(3) + ')';
    if (hudT <= 0) {
      hudT = 0.15;
      if (mode === 'race') {
        if (G.type === 'foot') $('h-time').textContent = fmtShort(G.timeLeft);
        else if (G.type === 'free') { $('h-time').textContent = fmtShort(G.ev ? G.ev.t : raceTime); if (!G.ev) $('h-lap').textContent = (G.dist / 1000).toFixed(1) + ' km'; drawMini(); }
        else {
          $('h-pos').textContent = standings().indexOf(player) + 1;
          $('h-lap').textContent = clamp(player.lap, 1, G.laps);
          $('h-time').textContent = fmt(raceTime);
          $('wrong').hidden = !(Math.cos(wrap(player.h - T.heading(player.idx))) < -0.3 && Math.abs(player.v) > 3);
          if (G.type === 'items') { const ic = $('h-icon'); ic.hidden = !player.item; if (player.item && ic.dataset.it !== player.item) { ic.dataset.it = player.item; const g = ic.getContext('2d'); g.clearRect(0, 0, 96, 96); g.drawImage(iconTex(player.item).image, 0, 0); } if (!player.item) ic.dataset.it = ''; }
          if (G.type === 'items') $('h-item').textContent = player.item ? 'Objet : ' + ITEM_NAMES[player.item] : player.shieldT > 0 ? 'Bouclier actif' : player.ghostT > 0 ? 'Fantôme' : player.giantT > 0 ? 'Géant' : player.nitroT > 0 ? 'Nitro' : player.iceT > 0 ? 'Verglas' : player.magnetT > 0 ? 'Aimant' : '';
          drawMini();
        }
      } else if (G.type !== 'foot' && !gp.on) fillResults();
    }
    if (mode === 'race') $('h-drift').textContent = G.dr.cur >= 20 ? 'DÉRAPAGE ' + Math.round(G.dr.cur) : '';
    if (flashT > 0) { flashT -= dt; if (flashT <= 0) $('h-msg').textContent = ''; }
  }
  if (OW.open) stepMapInput(dt, pad.g); if (OW.beacon && OW.beacon.visible) OW.beacon.material.uniforms.time.value = time;
  stepStorm(dt); stepBend(dt);
  audio.offroad(mode === 'race' && player && player.offroad && player.y < 0.05 && Math.abs(player.v) > 3 ? clamp(Math.abs(player.v) / 45, 0.15, 0.8) * (1 + 0.4 * player.wheat) : 0);
  if (pudMat) pudMat.uniforms.time.value = time;
  G.lens *= Math.exp(-1.1 * dt);
  { const k = player && (mode === 'race') && player.inkT > 0 ? Math.min(1, player.inkT) : 0, el = $('ink'); if (k > 0) { el.hidden = false; el.style.opacity = k; } else if (!el.hidden) el.hidden = true; }
  ambientFx(dt, focus);
  if (toastT > 0) { toastT -= dt; if (toastT <= 0) $('toast').hidden = true; }
  if (mode !== 'pause') fx.update(dt);
  if (focus) world.update(camera, dt, time, focus.idx || 0);
  { const wd = world.theme && world.theme.vent ? 24 + Math.sin(time * 0.6) * 9 + Math.sin(time * 2.3) * 4 : world.theme && world.theme.orage ? 16 + Math.sin(time * 0.7) * 8 : world.theme && world.theme.rain === true ? 3 + Math.sin(time * 0.4) * 2 : 0;
    world.updateRain(camera, mode === 'pause' ? 0 : dt, focus ? -Math.sin(focus.h) * focus.v : 0, focus ? -Math.cos(focus.h) * focus.v : 0, wd, wd * 0.4);
    if (world.rain) world.rain.material.uniforms.flash.value = Math.max(0, storm.flash); }
  if (focus && focus.vis) { const cd = camera.getWorldDirection(sunW); updateSun(scene, renderer, focus.x, (focus.y || 0) + (focus.gY || 0), focus.z, cd.x, cd.z); }
  if (composer) {
    finalPass.uniforms.amt.value = blur; finalPass.uniforms.time.value = time;
    { const th = world.theme || {}, wetAir = th.rain === true ? (th.orage ? 1 : 0.6) : 0; bloomPass.strength += ((world.day && !th.rain ? 0.28 : 0.42) + 0.22 * wetAir - bloomPass.strength) * Math.min(1, dt * 2); bloomPass.radius = 0.6 + 0.25 * wetAir; bloomPass.threshold = world.day && !th.rain ? 1.7 : 1.0; finalPass.uniforms.brume.value = wetAir; finalPass.uniforms.jour.value = world.day && !th.rain ? 1 : 0; finalPass.uniforms.rayons.value = th.rayons ?? 0.6; }
    { const u = finalPass.uniforms, th = world.theme || {}, race = (mode === 'race' || mode === 'count') && player, kp = 1 - Math.exp(-6 * dt);
      u.pluie.value += (Math.max(world.rain && world.rain.visible && th.rain === true ? (th.orage ? 1 : 0.45) : 0, race ? G.lens : 0) - u.pluie.value) * Math.min(1, kp * (G.lens > u.pluie.value ? 4 : 1));   // une flaque traversée mouille l'objectif
      u.vit.value += ((race ? clamp((Math.abs(player.v) - 60) / 70, 0, 1) : 0) - u.vit.value) * kp;
      u.pousse.value += ((race && player.boosting ? (player.nitroT > 0 ? 1.4 : 1) : 0) - u.pousse.value) * kp; }
    const fu = finalPass.uniforms; fu.sunVis.value = 0;
    if (world.sunDir) {
      sunV.copy(camera.position).addScaledVector(world.sunDir, 1000).project(camera);
      const facing = camera.getWorldDirection(sunW).dot(world.sunDir);
      if (facing > 0 && Math.abs(sunV.x) < 1.25 && Math.abs(sunV.y) < 1.25) {
        fu.sunPos.value.set(sunV.x * 0.5 + 0.5, sunV.y * 0.5 + 0.5); fu.sunCol.value.copy(world.sunCol); fu.aspect.value = W / H;
        fu.sunVis.value = clamp(1.3 - Math.max(Math.abs(sunV.x), Math.abs(sunV.y)), 0, 1) * (world.theme.flare ?? 1);
      }
    }
    composer.render(dt);
  } else renderer.render(scene, camera);
  // résolution adaptative en mode Auto
  if (opts.qual === 'auto' && mode !== 'pause') {
    fpsAcc += dt; fpsN++;
    if (fpsN >= 45) {
      const fps = fpsN / fpsAcc; fpsAcc = 0; fpsN = 0;
      if (fps < 45 && dyn > 0.5) { dyn = Math.max(0.5, dyn - (fps < 30 ? 0.15 : 0.08)); good = 0; applySize(); }
      else if (fps > 56 && dyn < 1 && ++good >= 4) { dyn = Math.min(1, dyn + 0.05); good = 0; applySize(); }
    }
  }
  if (window.__shot) { window.__shot = false; window.__ready = true; }
}

// ---------- monde ouvert : carte, balise GPS, activités ----------
// Activités posées sur la route de la Vallée Ouverte : radars de vitesse (sur les longues lignes droites) et zones de dérapage
// (dans les enchaînements de virages). Chacune a trois étoiles à décrocher ; les records sont gardés et rapportent des crédits.
const OW = { acts: [], wp: null, route: null, routeT: 0, beacon: null, open: false, prevMode: 'race', zone: null, gpsT: 0 };
const actRec = store.get('acts', {});
const RADAR_NOMS = ['Radar des Peupliers', 'Radar du Moulin', 'Radar de la Plaine', 'Radar des Granges', 'Radar du Lac', 'Radar des Crêtes'];
const DERIVE_NOMS = ['Dérapage des Lacets', 'Dérapage du Vallon', 'Dérapage des Vergers', 'Dérapage du Col'];
const isOpenWorld = () => G.type === 'free' && T && T.def.ouvert;
function buildActs() {
  OW.acts = []; OW.zone = null;
  const N = T.N, win = (i, n) => { let a = 0; for (let k = -n; k <= n; k++) a += Math.abs(T.k[(i + k + N) % N]); return a; };
  const pickSpots = (count, score, gap) => { const out = []; const cand = []; for (let i = 0; i < N; i += 5) cand.push([score(i), i]); cand.sort((a, b) => b[0] - a[0]);
    for (const [, i] of cand) { if (out.length >= count) break; if (Math.min(i, N - i) < 60) continue; if (out.every(j => Math.min(Math.abs(i - j), N - Math.abs(i - j)) > gap)) out.push(i); } return out.sort((a, b) => a - b); };
  const exist = (i) => OW.acts.some(a => Math.min(Math.abs(a.idx - i), N - Math.abs(a.idx - i)) < N / 30);
  pickSpots(6, i => -win(i, 60), N / 9).forEach((i, n) => { T.point(i, 0, tmp);
    OW.acts.push({ type: 'radar', id: 'r' + n, idx: i, x: tmp.x, z: tmp.z, nom: RADAR_NOMS[n % 6], desc: 'Radar de vitesse : passe le plus vite possible', paliers: [150, 200, 250], fmt: (v) => Math.round(v) + ' km/h' }); });
  pickSpots(4, i => win(i, 70), N / 7).filter(i => !exist(i)).forEach((i, n) => { const L = 140; T.point(i, 0, tmp);   // zone de 280 points de route (~840 m)
    OW.acts.push({ type: 'derive', id: 'd' + n, idx: i, i0: (i - L + N) % N, i1: (i + L) % N, x: tmp.x, z: tmp.z, nom: DERIVE_NOMS[n % 4], desc: 'Zone de dérapage : enchaîne les glisses', paliers: [400, 1000, 2000], fmt: (v) => Math.round(v).toLocaleString('fr-FR') + ' pts' }); });
  // épreuves : sprints sur route contre sept pilotes, un par région (et la grande traversée)
  if (world.regions) {
    const EVS = [['prairie', 'Sprint des Prairies', 5], ['foret', 'Course de la Forêt', 6], ['montagne', 'Montée du Pic Blanc', 7], ['desert', 'Raid du Désert Rouge', 8],
      ['cote', 'Corniche d\'Azurine', 6], ['ville', 'Grand Prix de Néon City', 5], ['prairie', 'Défi du Festival', 3], ['foret', 'Grande Traversée', 16]];
    EVS.forEach(([rid, nom, km], n) => { const rg = world.regions.find(r => r.id === rid), span = ((rg.f1 - rg.f0) % 1 + 1) % 1, f = (rg.f0 + span * (n >= 6 ? 0.55 : 0.12)) % 1;
      const i = Math.floor(f * T.N); T.point(i, 0, tmp);
      OW.acts.push({ type: 'course', id: 'e' + n, idx: i, len: Math.round(km * 1000 / T.ds), km, x: tmp.x, z: tmp.z, nom, desc: 'Épreuve · ' + km + ' km contre 7 pilotes', fmt: (r) => r ? r + (r === 1 ? 're' : 'e') + ' place' : '—' }); });
  }
  for (const a of OW.acts) { a.best = actRec[a.id] || 0; a.stars = a.type === 'course' ? () => !a.best ? 0 : a.best === 1 ? 3 : a.best <= 3 ? 2 : 1 : () => a.paliers.filter(p => a.best >= p).length; }
  // portiques au bord de la route : radar orange, entrée et sortie des zones de dérapage en violet
  const panel = (txt, col) => { const cv = document.createElement('canvas'); cv.width = 256; cv.height = 64; const g = cv.getContext('2d'); g.fillStyle = '#0b0c12'; g.fillRect(0, 0, 256, 64); g.strokeStyle = col; g.lineWidth = 6; g.strokeRect(3, 3, 250, 58);
    g.fillStyle = col; g.font = 'italic 700 34px "Chakra Petch", sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(txt, 128, 34); const t = new THREE.CanvasTexture(cv); t.colorSpace = THREE.SRGBColorSpace; return t; };
  const gate = (i, txt, col) => { const w = T.half + 2.2, h = T.heading(i), gy = groundAt(T.px[i], T.pz[i], i), grp = new THREE.Group();
    const post = new THREE.MeshStandardMaterial({ color: 0x2a2c33, metalness: 0.8, roughness: 0.35 });
    for (const sd of [-1, 1]) { const m = new THREE.Mesh(new THREE.BoxGeometry(0.35, 6.4, 0.35), post); m.position.set(sd * w, 3.2, 0); grp.add(m); }
    const bar = new THREE.Mesh(new THREE.BoxGeometry(w * 2 + 0.6, 0.5, 0.5), post); bar.position.y = 6.2; grp.add(bar);
    const pm = new THREE.Mesh(new THREE.PlaneGeometry(5.6, 1.4), new THREE.MeshBasicMaterial({ map: panel(txt, col), color: new THREE.Color(1.6, 1.6, 1.6), side: THREE.DoubleSide })); pm.position.set(0, 7.3, 0); grp.add(pm);
    const strip = new THREE.Mesh(new THREE.BoxGeometry(w * 2 + 0.6, 0.12, 0.6), new THREE.MeshBasicMaterial({ color: new THREE.Color(col).multiplyScalar(3) })); strip.position.y = 5.92; grp.add(strip);
    grp.position.set(T.px[i], gy, T.pz[i]); grp.rotation.y = h; objs.add(grp); if (Q.shadow) shadowize(grp, true); };
  for (const a of OW.acts) { if (a.type === 'radar') gate(a.idx, 'RADAR', '#ff8a1f'); else if (a.type === 'derive') { gate(a.i0, 'DÉRAPAGE', '#c04bff'); gate(a.i1, 'FIN DE ZONE', '#c04bff'); } else gate(a.idx, 'ÉPREUVE', '#e8b400'); }
}
// a franchi le point de route i entre deux images (dans un sens ou dans l'autre)
const crossed = (p0, p1, i) => { const N = T.N, d = ((p1 - p0) % N + N * 1.5) % N - N / 2; if (Math.abs(d) > 40 || d === 0) return false; const a = ((i - p0) % N + N) % N, b = ((i - p1) % N + N) % N; return d > 0 ? (a > 0 && a <= d) : (b > 0 && b <= -d); };
const inSpan = (i, a, b) => a <= b ? i >= a && i <= b : i >= a || i <= b;
function actResult(a, v) {
  const before = a.stars(), rec = v > a.best; if (rec) { a.best = v; actRec[a.id] = v; store.set('acts', actRec); }
  const st = a.stars(), gain = rec ? Math.max(0, st - before) * 750 + (st ? 150 : 0) : 0;
  if (gain) { eco.cash += gain; saveEco(); refreshCash(); }
  showBanner(a, v, st, rec, gain);
  if (rec && st > before) audio.chime(); else audio.beep(rec ? 880 : 520, 0.15);
  if (rec && a.type === 'radar') voix('record', 5);
}
let bannerT = 0;
function showBanner(a, v, st, rec, gain) {
  const el = $('actban'); el.className = 'act-' + a.type; el.hidden = false; bannerT = 4.5;
  el.innerHTML = `<small>${a.nom}</small><b>${a.fmt(v)}</b><span>${[0, 1, 2].map(k => k < st ? '★' : '☆').join('')}</span><em>${rec ? 'Nouveau record' + (gain ? ' · +' + cr(gain) : '') : 'Record : ' + a.fmt(a.best)}</em>`;
}
// festival et villages : voitures exposées qui tournent, nom du lieu à l'arrivée, feux d'artifice au-dessus du festival
const FW_COLS = [[1, 0.2, 0.85], [0.15, 0.9, 1], [1, 0.82, 0.25], [0.5, 1, 0.35], [1, 0.35, 0.15], [0.75, 0.45, 1], [1, 1, 1]];
function showRegion(rg) { const el = $('regban'); el.textContent = rg.nom; el.hidden = false; el.classList.remove('go'); void el.offsetWidth; el.classList.add('go'); clearTimeout(showRegion.t); showRegion.t = setTimeout(() => { el.hidden = true; }, 4200); }
function stepFestival(dt) {
  for (const sw of G.show || []) sw.vis.root.rotation.y += sw.sp * dt;
  if (!world.sites || !player) return;
  let here = null; for (const st of world.sites) if (Math.hypot(player.x - st.x, player.z - st.z) < st.r) { here = st; break; }
  if (here !== OW.here) { OW.here = here; if (here) { flash(here.t === 'festival' ? 'Bienvenue au ' + here.nom : here.nom); if (here.t === 'village') voix('v' + world.sites.filter(st => st.t === 'village').indexOf(here), 60); else if (OW.welcomed) voix('bienvenue', 180); } }
  if (world.regionOf) { const rg = world.regionOf(player.idx); if (rg !== OW.reg) { const first = !OW.reg; OW.reg = rg; if (!first) { flash(rg.nom); showRegion(rg); voix('r_' + rg.id, 30); } } }
  const fest = world.sites.find(st => st.t === 'festival'); if (!fest) return;
  const dist = Math.hypot(player.x - fest.x, player.z - fest.z);
  OW.rockets = OW.rockets || [];
  if (dist < 1400) { OW.fwT = (OW.fwT ?? 1) - dt; if (OW.fwT <= 0) { OW.fwT = world.day ? 1.8 + Math.random() * 2.6 : 0.5 + Math.random() * 1.2;
    const a = Math.random() * 6.283, r = Math.random() * 70; OW.rockets.push({ x: fest.x + fest.ux * 60 + Math.cos(a) * r, z: fest.z + fest.uz * 60 + Math.sin(a) * r, y: 1, vy: 50 + Math.random() * 16, c: FW_COLS[Math.floor(Math.random() * FW_COLS.length)] }); } }
  for (let k = OW.rockets.length - 1; k >= 0; k--) { const r = OW.rockets[k]; r.y += r.vy * dt; r.vy -= 22 * dt;
    fx.fireP.spawn(r.x, r.y, r.z, (Math.random() - 0.5) * 2, -6, (Math.random() - 0.5) * 2, 0.45, 2.4, 0.3, 3, 2, 1, 1, 0, 2);
    if (r.vy < 7) { OW.rockets.splice(k, 1); const [cr0, cg, cb] = r.c, big = 0.8 + Math.random() * 0.6;
      for (let i = 0; i < 130; i++) { const u = Math.random() * 2 - 1, th2 = Math.random() * 6.283, q = Math.sqrt(1 - u * u), sp = 26 * big * (0.85 + Math.random() * 0.3);
        fx.fireP.spawn(r.x, r.y, r.z, Math.cos(th2) * q * sp, u * sp, Math.sin(th2) * q * sp, 1.3 + Math.random() * 0.9, 7 * big, 1.2, cr0 * 4, cg * 4, cb * 4, 1, 6, 1.5); }
      const d2 = Math.hypot(player.x - r.x, player.z - r.z); if (d2 < 1100) audio.boom(0.5 * (1 - d2 / 1100)); } }
}
function stepActs(dt, prevIdx) {
  if (bannerT > 0) { bannerT -= dt; if (bannerT <= 0) $('actban').hidden = true; }
  if (!isOpenWorld() || mode !== 'race' || !player) return;
  const p = player, lat = Math.abs(T.lateral(p.x, p.z, p.idx));
  for (const a of OW.acts) {
    if (a.type === 'radar' && lat < T.half + 8 && crossed(prevIdx, p.idx, a.idx)) actResult(a, Math.abs(p.v) * 3.6);
    if (a.type === 'derive') {
      const inside = inSpan(p.idx, a.i0, a.i1) && lat < T.half + 14;
      if (inside && OW.zone !== a) { OW.zone = a; a.start = G.dr.total + G.dr.cur; a.cnt = 0; flash(a.nom + ' : dérape !'); voix('derive', 40); }
      if (OW.zone === a) { a.cnt = Math.max(a.cnt, G.dr.total + G.dr.cur - a.start); $('h-drift').textContent = 'ZONE ' + Math.round(a.cnt);
        if (!inside) { OW.zone = null; if (a.cnt > 20) actResult(a, a.cnt); } }
    }
  }
}
// balise GPS : itinéraire par la route (dans le sens le plus court), puis tout droit jusqu'au point s'il est dans les champs
function nearestRoad(x, z) { let bi = 0, bd = 1e18; for (let i = 0; i < T.N; i += 2) { const dx = x - T.px[i], dz = z - T.pz[i], d = dx * dx + dz * dz; if (d < bd) { bd = d; bi = i; } } return [bi, Math.sqrt(bd)]; }
function setWaypoint(x, z) {
  if (x === null || x === undefined) { OW.wp = null; OW.route = null; if (OW.beacon) OW.beacon.visible = false; $('h-gps').hidden = true; if (OW.open) worldMap.draw(); return; }
  const [j, d] = nearestRoad(x, z); OW.wp = [x, z, j, d]; computeRoute(); voix('gps', 6);
  if (!OW.beacon) {
    OW.beacon = new THREE.Mesh(new THREE.CylinderGeometry(1.4, 1.4, 260, 16, 1, true), new THREE.ShaderMaterial({ transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, side: THREE.DoubleSide, fog: false,
      uniforms: { time: { value: 0 } }, vertexShader: 'varying vec2 vU; void main(){ vU = uv; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
      fragmentShader: 'uniform float time; varying vec2 vU; void main(){ float a = (1.0 - vU.y) * (0.55 + 0.45*sin(vU.y*40.0 - time*6.0)) * (0.6 + 0.4*abs(sin(vU.x*3.1416))); gl_FragColor = vec4(vec3(0.1, 0.9, 1.0)*1.8*a, a); }' }));
    OW.beacon.layers.set(1); OW.beacon.frustumCulled = false; OW.beacon.userData.keep = true; scene.add(OW.beacon);
  }
  OW.beacon.position.set(x, groundAt(x, z, j) + 130, z); OW.beacon.visible = true;
  if (OW.open) worldMap.draw();
}
function computeRoute() {
  if (!OW.wp || !player) return;
  const N = T.N, i0 = player.idx, j = OW.wp[2], fwd = ((j - i0) % N + N) % N, dir = fwd <= N / 2 ? 1 : -1, n = dir > 0 ? fwd : N - fwd, idx = [];
  for (let k = 0; k <= n; k += 3) idx.push(((i0 + dir * k) % N + N) % N); idx.push(j);
  OW.route = { idx, end: OW.wp[3] > T.half + 6 ? [OW.wp[0], OW.wp[1]] : null, len: n * T.ds + (OW.wp[3] > T.half + 6 ? OW.wp[3] : 0) };
  const g = $('h-gps'); g.hidden = false;
  const left = Math.hypot(OW.wp[0] - player.x, OW.wp[1] - player.z) < 25 ? 0 : OW.route.len;
  g.textContent = left ? '◆ ' + (left / 1000).toLocaleString('fr-FR', { minimumFractionDigits: 1, maximumFractionDigits: 1 }) + ' km' : '◆ Arrivé';
  if (!left) { flash('Destination atteinte'); setWaypoint(null); audio.chime(); voix('arrive', 5); }
}
function travelTo(x, z) {
  endEvent(true);
  const [j] = nearestRoad(x, z); T.point(j, 2.3, tmp);
  Object.assign(player, { x: tmp.x, z: tmp.z, h: T.heading(j), idx: j, v: 0, u: 0, y: 0, vy: 0, driftA: 0, spinT: 0 }); player.total = j;
  trail.length = 0; skids.clear(); fx.clear(); chaseSnap = true; OW.zone = null;
  closeMap(); flash('Voyage rapide'); computeRoute(); voix('voyage', 3);
}
const worldMap = new WorldMap($('carte'), {
  state: () => ({ world, player, traffic: G.traffic, acts: OW.acts, route: OW.route, wp: OW.wp }),
  waypoint: (x, z) => setWaypoint(x, z), travel: (x, z) => travelTo(x, z), close: () => closeMap(), event: (a) => startEvent(a),
});
function openMap() {
  if (!isOpenWorld() || OW.open || !(mode === 'race' || mode === 'pause')) return;
  if (mode === 'pause') togglePause();
  OW.open = true; OW.prevMode = mode; mode = 'map'; audio.engine(null); audio.skid(0); audio.scrape(0); audio.offroad(0);
  $('cm-title').textContent = T.def.nom; worldMap.cross = app.classList.contains('pad') || app.classList.contains('kb'); worldMap.open();
}
function closeMap() { if (!OW.open) return; OW.open = false; $('carte').hidden = true; mode = OW.prevMode === 'map' ? 'race' : OW.prevMode; last = performance.now(); }
$('bcarte').onclick = openMap;
$('bevent').onclick = () => { if (OW.evNear) startEvent(OW.evNear); };
addEventListener('keydown', (e) => {
  if (e.code === 'KeyM' && e.target.tagName !== 'INPUT') { if (OW.open) closeMap(); else openMap(); return; }
  if (e.code === 'KeyE' && OW.evNear && mode === 'race') { startEvent(OW.evNear); return; }
  if (!OW.open) return;
  if (e.code === 'Escape') { closeMap(); e.stopImmediatePropagation(); }
  else if (e.code === 'Enter' || e.code === 'Space') worldMap.tapCenter();
  else if (e.code === 'KeyF' && worldMap.sel) travelTo(worldMap.sel.x, worldMap.sel.z);
}, true);
const mapKeys = {}; addEventListener('keydown', (e) => { mapKeys[e.code] = true; }); addEventListener('keyup', (e) => { mapKeys[e.code] = false; });
function stepMapInput(dt, g) {
  let dx = (mapKeys.ArrowRight || mapKeys.KeyD ? 1 : 0) - (mapKeys.ArrowLeft || mapKeys.KeyA || mapKeys.KeyQ ? 1 : 0), dy = (mapKeys.ArrowDown || mapKeys.KeyS ? 1 : 0) - (mapKeys.ArrowUp || mapKeys.KeyW || mapKeys.KeyZ ? 1 : 0);
  let dz = (mapKeys.Equal || mapKeys.NumpadAdd ? 1 : 0) - (mapKeys.Minus || mapKeys.NumpadSubtract || mapKeys.Digit6 ? 1 : 0);
  if (g) { const ax = g.axes[0] || 0, ay = g.axes[1] || 0; if (Math.abs(ax) > 0.15) dx += ax; if (Math.abs(ay) > 0.15) dy += ay; const b = (i) => g.buttons[i] ? g.buttons[i].value || (g.buttons[i].pressed ? 1 : 0) : 0; dz += b(7) - b(6); }
  if (dx || dy || dz) worldMap.nudge(dx, dy, dz, dt);
}

// ---------- épreuves : départ arrêté, sept pilotes, classement en direct, arrivée ----------
const EV_GAINS = [6000, 4000, 2800, 1800, 1200, 900, 700, 500];
function startEvent(a) {
  if (!isOpenWorld() || !player) return;
  closeMap(); endEvent(true);
  const N = T.N, used = new Set([selCar]), riv = [];
  const pool = CARS.map((d, i) => i).filter(i => i !== selCar && !CARS[i].vol);
  for (let k = 0; k < 7; k++) {
    const def = CARS[pool[(k * 3 + a.idx) % pool.length]], c = makeCarEntity(def, PAINTS[(k * 5 + 1) % PAINTS.length], false, PILOTES[(k + a.idx) % PILOTES.length], DIFFS[clamp(setup.diff, 0, 4)]);
    c.ai.free = true; c.ai.ev = true; c.ai.pass = 0; riv.push(c); used.add(def);
  }
  // grille : deux colonnes, rangées tous les 9 m derrière la ligne ; le joueur part au milieu du peloton
  const grid = [...riv.slice(0, 4), player, ...riv.slice(4)];
  grid.forEach((c, k) => { const row = Math.floor(k / 2), col = k % 2 ? 2.6 : -2.6, i = ((a.idx - 4 - Math.round(row * 9 / T.ds)) % N + N) % N; T.point(i, col, tmp);
    Object.assign(c, { x: tmp.x, z: tmp.z, h: T.heading(i), idx: i, total: i, v: 0, u: 0, y: 0, vy: 0, driftA: 0, spinT: 0 }); c.ai.base = c.ai.off = col; c.evFin = 0; });
  G.ev = { a, riv, t: 0, done: false, finish: 0 };
  // les autres pilotes et la circulation proches de la grille s'écartent (on les replace ailleurs sur le tour)
  for (const c of cars) if (c.ai && c.ai.free && !c.ai.ev && Math.min(Math.abs(c.idx - a.idx), N - Math.abs(c.idx - a.idx)) < 400) { const j = Math.floor(a.idx + N / 2 + Math.random() * 2000) % N; T.point(j, 2.3, tmp); Object.assign(c, { x: tmp.x, z: tmp.z, h: T.heading(j), idx: j, total: j }); }
  for (const t of G.traffic) if (Math.min(Math.abs(t.s - a.idx), N - Math.abs(t.s - a.idx)) < 300) t.s = (t.s + N / 3) % N;
  trail.length = 0; skids.clear(); fx.clear(); OW.zone = null; setWaypoint(null);
  $('h-posbox').hidden = false; $('h-tot').textContent = 8; flash(a.nom); evBanner(a.nom, a.desc);
  mode = 'count'; countT = 4.2; countN = 5; chaseSnap = true; $('count').hidden = false; $('count').textContent = '';
  if (window.__voix) window.__voix('depart');
}
const evProg = (c) => { const N = T.N; let p = ((c.idx - G.ev.a.idx) % N + N) % N; if (p > N - 600) p -= N; return p; };
function stepEvent(dt) {
  const E = G.ev; if (!E || E.done) return;
  E.t += dt;
  const all = [player, ...E.riv];
  for (const c of all) if (!c.evFin && evProg(c) >= E.a.len && E.t > 1) { c.evFin = ++E.finish; c.evTime = E.t; if (c !== player) { c.ai.skill = DIFFS[0]; } }
  const order = all.slice().sort((p, q) => (p.evFin && q.evFin) ? p.evFin - q.evFin : p.evFin ? -1 : q.evFin ? 1 : evProg(q) - evProg(p));
  const rank = order.indexOf(player) + 1;
  if (rank !== E.rank) { E.rank = rank; $('h-pos').textContent = rank; }
  for (const c of E.riv) c.tagRank = order.indexOf(c) + 1;
  const left = Math.max(0, E.a.len - evProg(player)) * T.ds;
  $('h-lap').textContent = (left / 1000).toFixed(1) + ' km'; $('h-laplabel').textContent = 'Arrivée';
  if (player.evFin) {
    E.done = true; const r = player.evFin, gain = Math.round(EV_GAINS[r - 1] * DIFF_GAIN[setup.diff] * (0.6 + E.a.km / 10)), a = E.a;
    const rec = !a.best || r < a.best; if (rec) { a.best = r; actRec[a.id] = r; store.set('acts', actRec); }
    eco.cash += gain; saveEco(); refreshCash();
    showBanner(a, r, a.stars(), rec, gain); $('actban').querySelector('b').textContent = r + (r === 1 ? 're place' : 'e place') + ' · ' + fmt(player.evTime);
    if (window.__voix) window.__voix(r === 1 ? 'victoire' : r <= 3 ? 'podium' : 'arrivee');
    if (r === 1) audio.chime();
    setTimeout(() => { if (G.ev === E) endEvent(); }, 9000);
  }
  if (E.t > 900) endEvent();   // abandon au bout de 15 minutes
}
function endEvent(silent) {
  const E = G.ev; if (!E) return; G.ev = null;
  for (const c of E.riv) { scene.remove(c.vis.root); disposeCar(c.vis); const k = cars.indexOf(c); if (k >= 0) cars.splice(k, 1); }
  if (!silent && isOpenWorld()) { $('h-posbox').hidden = true; $('h-laplabel').textContent = 'Distance'; }
  if (silent) $('h-posbox').hidden = true;
}
function evBanner(t, sub) { const el = $('regban'); el.innerHTML = t + '<small>' + sub + '</small>'; el.hidden = false; el.classList.remove('go'); void el.offsetWidth; el.classList.add('go'); clearTimeout(showRegion.t); showRegion.t = setTimeout(() => { el.hidden = true; }, 4200); }
// noms au-dessus des pilotes (et leur place pendant une épreuve)
const tagCache = new Map();
function tagTex(txt, col) { const key = txt + col; if (tagCache.has(key)) return tagCache.get(key);
  const cv = document.createElement('canvas'); cv.width = 256; cv.height = 64; const g = cv.getContext('2d');
  g.font = 'italic 700 34px "Chakra Petch", sans-serif'; const w = Math.min(250, g.measureText(txt).width + 30);
  g.fillStyle = 'rgba(8,10,18,0.72)'; g.beginPath(); g.roundRect((256 - w) / 2, 8, w, 48, 10); g.fill(); g.fillStyle = col; g.fillRect((256 - w) / 2, 52, w, 4);
  g.fillStyle = '#fff'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(txt, 128, 33);
  const t = new THREE.CanvasTexture(cv); t.colorSpace = THREE.SRGBColorSpace; tagCache.set(key, t); return t; }
function stepTags() {
  for (const c of cars) { if (c.isPlayer || !c.ai || !c.ai.free) continue;
    const d = Math.hypot(c.x - camera.position.x, c.z - camera.position.z), show = d < 140 && d > 4;
    if (!c.tag && show) { c.tag = new THREE.Sprite(new THREE.SpriteMaterial({ transparent: true, depthWrite: false, depthTest: true })); c.tag.layers.set(1); c.tag.renderOrder = 30; c.vis.root.add(c.tag); }
    if (!c.tag) continue; c.tag.visible = show; if (!show) continue;
    const txt = (G.ev && c.ai.ev ? c.tagRank + ' · ' : '') + c.name, col = c.ai.ev ? '#ffd23f' : '#19e6ff', tex = tagTex(txt, col);
    if (c.tag.material.map !== tex) { c.tag.material.map = tex; c.tag.material.needsUpdate = true; }
    const k = 0.7 + d / 70; c.tag.scale.set(3.2 * k / c.scale, 0.8 * k / c.scale, 1); c.tag.position.set(0, 2.1 + d * 0.012, 0); }
}

// ---------- compte-tours ----------
// arc de 240° (de 7 h à 5 h) ; régime simulé d'après le rapport : il grimpe dans chaque rapport et retombe au passage du suivant
const TACHO = { A0: 150, SWEEP: 240, R: 82, L: 0, rpm: 0.1, gearTxt: '', red: false };
function tachoArc(a0, a1, r) { const p = (a) => [100 + r * Math.cos(a * Math.PI / 180), 100 + r * Math.sin(a * Math.PI / 180)], [x0, y0] = p(a0), [x1, y1] = p(a1);
  return `M${x0.toFixed(2)} ${y0.toFixed(2)} A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`; }
function tachoInit() {
  const { A0, SWEEP, R } = TACHO; TACHO.L = R * SWEEP * Math.PI / 180;
  $('t-bg').setAttribute('d', tachoArc(A0, A0 + SWEEP, R)); $('t-rpm').setAttribute('d', tachoArc(A0, A0 + SWEEP, R)); $('t-red').setAttribute('d', tachoArc(A0 + SWEEP * 0.85, A0 + SWEEP, R));
  let h = '';
  for (let i = 0; i <= 45; i++) { const a = (A0 + SWEEP * i / 45) * Math.PI / 180, big = i % 5 === 0, r0 = big ? 66 : 70, r1 = 75, c = Math.cos(a), s = Math.sin(a);
    h += `<line x1="${(100 + c * r0).toFixed(1)}" y1="${(100 + s * r0).toFixed(1)}" x2="${(100 + c * r1).toFixed(1)}" y2="${(100 + s * r1).toFixed(1)}" stroke="${i >= 39 ? '#ff4a55' : 'rgba(243,241,255,' + (big ? 0.85 : 0.35) + ')'}" stroke-width="${big ? 2.2 : 1}"/>`;
    if (big) h += `<text x="${(100 + c * 56).toFixed(1)}" y="${(100 + s * 56).toFixed(1)}">${i / 5}</text>`; }
  $('t-ticks').innerHTML = h;
}
function tachoUpdate(c, dt) {
  const sp = Math.abs(c.v), g = clamp(sp / Math.max(1, c.phys.vmax), 0, 1) * 6, gi = Math.min(5, Math.floor(g)), gas = c.boosting ? 1 : c.inp ? (c.inp.gas || 0) : 0;
  let target = sp < 0.6 ? 0.1 + 0.05 * gas : 0.24 + 0.72 * (gi < 5 ? g - gi : Math.min(1, (g - 5) * 0.9 + 0.1));
  if (c.drifting || (c.slip || 0) > 4) target = Math.min(0.97, target + 0.12);           // en glisse, les roues patinent : le moteur s'emballe
  target = Math.min(0.99, target * (0.9 + 0.1 * gas) + Math.sin(time * 40) * 0.004 * gas);
  TACHO.rpm += (target - TACHO.rpm) * (1 - Math.exp(-(target < TACHO.rpm ? 16 : 9) * dt));
  const r = TACHO.rpm, el = $('t-rpm');
  el.setAttribute('stroke-dasharray', (TACHO.L * r).toFixed(1) + ' 999');
  const col = r > 0.85 ? '#ff2a3a' : r > 0.7 ? '#ffb020' : '#19e6ff'; if (el.getAttribute('stroke') !== col) { el.setAttribute('stroke', col); el.style.color = col; }
  const txt = c.v < -0.5 ? 'R' : sp < 0.6 ? 'N' : String(gi + 1); if (txt !== TACHO.gearTxt) { TACHO.gearTxt = txt; $('h-gear').textContent = txt; }
  const red = r > 0.9 && gas > 0.5; if (red !== TACHO.red) { TACHO.red = red; $('tacho').classList.toggle('redline', red); }
}

// ---------- démarrage ----------
window.__nn = {
  SH, OW, startEvent(a) { startEvent(a); }, get ev() { return G.ev; }, openMap() { openMap(); }, travel(x, z) { travelTo(x, z); }, setWaypoint(x, z) { setWaypoint(x, z); }, get mode() { return mode; }, get cars() { return cars; }, get T() { return T; }, get world() { return world; }, setup, opts, G, ball, scene, camera, renderer,
  // avance la simulation sans rendu (tests)
  run(seconds, step = 1 / 60) {
    for (let t = 0; t < seconds; t += step) simSteps(step, G.type === 'foot' ? stepFoot : simulate);
    return cars.map(c => ({ n: c.name, lap: c.lap, idx: c.idx, v: +c.v.toFixed(1), best: c.bestLap }));
  },
  go(m) { mode = m; }, audio, music, set garageAng(v) { garageAng = v; garageDrag = { x: 0, a: v }; }, garageShow(i) { garageShow(i); }, eco, customs, applyCustoms() { edDirty = true; edShape.add(0); edApply(); }, get player() { return player; }, get RU() { return RU; }, give(it) { player.item = it; useItem(player); }, start(t) { startGame(t); }, set auto(v) { autoPilot = v; }, gp, gpStart(i) { gp.sel = i; gpStart(); }, gpNext, fx, toggleLine, CARS, TRACKS, COUPES, pick(i) { selCar = i; },
  freeze() { mode = 'count'; countT = 1e9; countN = 99; chaseSnap = true; $('count').hidden = true; },
};
(async () => {
  try {
    setupPost();
    $('loadmsg').textContent = 'Chargement des véhicules…';
    await resolveModels();
    await new Promise(r => setTimeout(r, 30));
    await music.loadPerso(); music.setVolume(opts.volMus);
    buildOptions(); audio.setSound(opts.son); setVoix(opts.voix); radioText(); tachoInit();
    toMenu();
    requestAnimationFrame(frame);
    window.__booted = true;
  } catch (e) {
    console.error(e);
    $('loadmsg').textContent = 'Le jeu ne peut pas démarrer sur cet appareil (WebGL indisponible).';
    window.__err = String(e && e.stack || e);
  }
})();
