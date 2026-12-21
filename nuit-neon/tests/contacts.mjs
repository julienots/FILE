import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const src = readFileSync(new URL('../src/main.js', import.meta.url),'utf8');
const clip = (a,b) => src.slice(src.indexOf(a),src.indexOf(b,src.indexOf(a)));
const cars = [];
const [hit,steps] = Function('cars', `
  const G={traffic:[]}, fx={spark(){},ember(){}}, clamp=(v,l,h)=>Math.max(l,Math.min(v,h));
  ${clip('const velOf =','function stepCar')}
  ${clip('function discs(', 'function collide(list)')}
  ${clip('function simSteps(', '// fumée, flammes')}
  return [collidePair,simSteps]`)(cars);
const car = (x=0,z=0,v=0)=>({x,z,v,u:0,y:0,h:0,scale:1,mass:1,yawK:0,dmg:0,vis:{half:1,len:2}});
let a=car(), b=car();
hit(a,b);
assert.ok(Math.abs(a.x-b.x)>1.89);
a=car(0,0,20); b=car(0,-3.9,-20);
hit(a,b);
assert.ok(a.v<0 && Math.abs(a.v+b.v)<1e-8 && a.v>-5);
a=car(0,0,20); b=car(.7,-3.6); b.mass=2;
hit(a,b);
assert.ok(Math.abs(a.v+2*b.v-20)<1e-8 && Math.abs(a.yawK)>0);
a=car(0,0,-10); b=car(0,-3.9);
hit(a,b); assert.equal(a.v,-10);
a=car(0,0,10); b=car(0,-3.9); b.y=3;
hit(a,b); assert.equal(a.v,10);
a=car(0,0,20); b=Object.assign(car(0,-3.9),{rail:true,cur:10,stun:0});
hit(a,b);assert.equal(b.z,-3.9);assert.equal(b.cur,5);
for(const hz of [20,30,60,120]){
  a=car(0,4,100); b=car(0,-4,-100);
  cars.splice(0,2,a,b);
  for(let i=0;i<hz/10;i++)steps(1/hz,dt=>{a.z-=a.v*dt;b.z-=b.v*dt;hit(a,b)});
  assert.ok(a.z>b.z && a.v<0 && b.v>0);
}
console.log('10 scénarios validés');
