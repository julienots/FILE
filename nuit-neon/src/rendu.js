// Ombres portées du soleil en temps réel (Nuit Néon 3.0).
// Une seule carte d'ombre, centrée devant la caméra et recalée sur la grille de ses texels (pas de scintillement),
// mise à jour une fois par image. Les matériaux standards (voitures, immeubles, troncs, fermes) la lisent via three.js ;
// les shaders maison (route, terrain, herbe, feuillage, accotements) la lisent avec ombreSoleil().
import * as THREE from 'three';

// uniformes partagés par tous les shaders maison (mêmes objets : une mise à jour suffit)
export const SH = { shMap: { value: null }, shMat: { value: new THREE.Matrix4() }, shOn: { value: 0 }, shTex: { value: 1 / 2048 }, shNb: { value: 0.1 } };

// filtrage : 12 échantillons en disque de Poisson, tournés au hasard à chaque pixel (pénombre douce, sans motif),
// fondu au bord de la zone couverte pour que la limite ne se voie jamais
export const SH_GLSL = `uniform sampler2D shMap; uniform mat4 shMat; uniform float shOn; uniform float shTex; uniform float shNb;
  float shUnpack(vec4 v){ return dot(v, (255.0/256.0) / vec4(256.0*256.0*256.0, 256.0*256.0, 256.0, 1.0)); }
  float ombreSoleil(vec3 wp, vec3 n){
    if (shOn < 0.5) return 1.0;
    vec4 c = shMat * vec4(wp + n * shNb, 1.0); vec3 s = c.xyz / c.w;
    float edge = min(min(s.x, 1.0 - s.x), min(s.y, 1.0 - s.y));
    if (edge <= 0.0 || s.z >= 1.0) return 1.0;
    float z = s.z - 0.0006, a = fract(sin(dot(wp.xz, vec2(12.9898, 78.233))) * 43758.5453) * 6.2832, ca = cos(a), sa = sin(a), r = shTex * 1.8, acc = 0.0;
    vec2 P[12]; P[0]=vec2(-0.326,-0.406); P[1]=vec2(-0.840,-0.074); P[2]=vec2(-0.696,0.457); P[3]=vec2(-0.203,0.621); P[4]=vec2(0.962,-0.195); P[5]=vec2(0.473,-0.480);
    P[6]=vec2(0.519,0.767); P[7]=vec2(0.185,-0.893); P[8]=vec2(0.507,0.064); P[9]=vec2(0.896,0.412); P[10]=vec2(-0.322,-0.933); P[11]=vec2(-0.792,-0.598);
    for (int i = 0; i < 12; i++) { vec2 o = vec2(P[i].x*ca - P[i].y*sa, P[i].x*sa + P[i].y*ca) * r; acc += step(z, shUnpack(texture2D(shMap, s.xy + o))); }
    return mix(1.0, acc / 12.0, smoothstep(0.0, 0.06, edge));
  }
`;

let sun = null, cfg = null;
const dir = new THREE.Vector3();
// light : lumière directionnelle du soleil (ou null : pas d'ombre) ; c : { res, size } (taille de la carte, demi-côté couvert en m)
export function attachSun(light, c) {
  sun = light && c ? light : null; cfg = c; SH.shOn.value = 0; SH.shMap.value = null;
  if (!sun) return;
  dir.copy(light.position).normalize();
  light.castShadow = true;
  const s = light.shadow; s.mapSize.set(c.res, c.res);
  if (s.map) { s.map.dispose(); s.map = null; }
  const cam = s.camera; cam.left = -c.size; cam.right = c.size; cam.top = c.size; cam.bottom = -c.size; cam.near = 1; cam.far = 900; cam.updateProjectionMatrix();
  const texel = 2 * c.size / c.res;
  s.bias = -0.0003; s.normalBias = texel * 1.2;
  SH.shTex.value = 1 / c.res; SH.shNb.value = texel * 1.5;
}
// x, y, z : point suivi (voiture) ; fx, fz : direction du regard (la zone couverte est décalée vers l'avant)
export function updateSun(scene, renderer, x, y, z, fx, fz) {
  if (!sun) return;
  if (!sun.target.parent) scene.add(sun.target);
  const t = 2 * cfg.size / cfg.res;
  // recalage sur la grille des texels, dans le repère de la lumière : les bords des ombres ne grouillent pas quand la caméra bouge
  const cx = x + fx * cfg.size * 0.45, cz = z + fz * cfg.size * 0.45;
  const up = Math.abs(dir.y) > 0.99 ? new THREE.Vector3(1, 0, 0) : new THREE.Vector3(0, 1, 0);
  const ax = new THREE.Vector3().crossVectors(up, dir).normalize(), ay = new THREE.Vector3().crossVectors(dir, ax);
  const p = new THREE.Vector3(cx, y, cz), u = Math.round(p.dot(ax) / t) * t - p.dot(ax), v = Math.round(p.dot(ay) / t) * t - p.dot(ay);
  p.addScaledVector(ax, u).addScaledVector(ay, v);
  sun.target.position.copy(p); sun.target.updateMatrixWorld();
  sun.position.copy(p).addScaledVector(dir, 400); sun.updateMatrixWorld();
  renderer.shadowMap.needsUpdate = true;
  if (sun.shadow.map) { SH.shMap.value = sun.shadow.map.texture; SH.shMat.value = sun.shadow.matrix; SH.shOn.value = 1; }
}
export const sunActive = () => !!sun;

// prépare un objet (voiture, décor) : reçoit les ombres partout où le matériau est éclairé, en projette si cast
export function shadowize(root, cast) {
  root.traverse((o) => {
    if (!o.isMesh) return;
    const m = Array.isArray(o.material) ? o.material[0] : o.material;
    if (!m) return;
    if (m.isMeshStandardMaterial || m.isMeshLambertMaterial || m.isMeshPhongMaterial) {
      o.receiveShadow = true;
      if (cast && !(m.transparent && m.blending === THREE.AdditiveBlending) && !m.transparent) {
        const g = o.geometry; if (!g.boundingBox) g.computeBoundingBox();
        if (o.isInstancedMesh || g.boundingBox.max.y - g.boundingBox.min.y > 0.25) o.castShadow = true;   // un sol plat ne projette rien : inutile de le dessiner dans l'ombre
      }
    } else if (cast && o.userData.caster) o.castShadow = true;
  });
}
