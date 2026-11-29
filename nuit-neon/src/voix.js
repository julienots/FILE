// Voix françaises (générées avec Piper) : présentateur du festival, annonces de lieu, GPS, épreuves.
// Chargées à la demande, jouées l'une après l'autre ; la musique baisse pendant qu'on parle.
import * as audio from './audio.js';
import * as music from './music.js';

const cache = new Map(), last = {};
const queue = [];
let playing = false, enabled = true;
export const setVoix = (v) => { enabled = v; };
// cooldown : délai minimal (s) avant de rejouer la même réplique
export function voix(id, cooldown = 10) {
  if (!enabled || !audio.soundOn()) return;
  const ctx = audio.getCtx(); if (!ctx) return;
  const now = performance.now() / 1000; if (last[id] && now - last[id] < cooldown) return; last[id] = now;
  load(ctx, id).then((buf) => { if (!buf) return; if (queue.length >= 2) queue.shift(); queue.push(buf); if (!playing) next(); });
}
function load(ctx, id) {
  if (!cache.has(id)) cache.set(id, fetch('voix/' + id + '.ogg').then(r => r.ok ? r.arrayBuffer() : null).then(b => b ? ctx.decodeAudioData(b) : null).catch(() => null));
  return cache.get(id);
}
function next() {
  const ctx = audio.getCtx(), buf = queue.shift();
  if (!buf || !ctx) { playing = false; music.setDuck(1); return; }
  playing = true; music.setDuck(0.35);
  const src = ctx.createBufferSource(), g = ctx.createGain(); src.buffer = buf; g.gain.value = 1.5;
  src.connect(g); g.connect(audio.voiceOut()); src.onended = () => setTimeout(next, 250); src.start();
}
