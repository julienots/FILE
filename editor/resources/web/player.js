"use strict";

function connectStorage(io,game) {
    const prefix="agr.web.1:"+JSON.stringify([location.pathname,game.name]);
    let data, dirty=false;
    try { data=JSON.parse(localStorage.getItem(prefix)); }
    catch (e) { console.warn("Local save unavailable", e); }
    // Never use saved keys as object properties on a shared prototype.
    const save=()=>Object.create(null);
    const copy=v=>Object.assign(save(),v);
    data={save:copy(data?.save),files:copy(data?.files),language:data?.language};
    io.flush=()=>{
        if (!dirty) return true;
        try {
            localStorage.setItem(prefix,JSON.stringify(data));
            dirty=false;
            return true;
        } catch (e) {
            if (!io.storageError) console.warn("Using a temporary in-memory save",e);
            io.storageError=true;
            return false;
        }
    };
    io.read=(area,key)=>data[area][key];
    io.write=(area,key,value)=>{
        if (value===undefined) delete data[area][key];
        else data[area][key]=value;
        dirty=true;
        return io.flush();
    };
    io.clearSaves=()=>{data.save=save();dirty=true;return io.flush();};
    io.languages=game.languages;
    function indexOf(code) {
        const lang=code.toLowerCase();
        const all=game.languages.map(k=>k.toLowerCase());
        const i=all.indexOf(lang);
        return i>=0?i:all.indexOf(lang.split(/[-_]/)[0]);
    }
    const prefs=[data.language,...(navigator.languages || [])].filter(v=>typeof v==="string");
    let col=prefs.map(indexOf).find(n=>n>=0)??0;
    io.tr=key=>{
        const values=Object.hasOwn(game.translations,key)?game.translations[key]:[];
        return values[col] || values[0] || key;
    };
    io.language=()=>game.languages[col]||"";
    io.setLanguage=code=>{
        const i=indexOf(code);
        if (i<0) return false;
        col=i;data.language=game.languages[i];dirty=true;io.flush();
        return true;
    };
}

function connectAudio(io,game) {
    const playing=new Map();
    const volumes=new Map(), muted=new Set();
    let next=1;
    const clamp=v=>Math.max(0,Math.min(1,v));
    function mix() {
        for (const {sound,bus,level} of playing.values()) {
            const master=bus==="Master"?1:(volumes.get("Master")??1);
            sound.volume=(muted.has("Master")||muted.has(bus))?0:clamp(master*level*(volumes.get(bus)??1));
        }
    }
    io.stop=id=>{
        const track=playing.get(id);
        if (!track) return false;
        track.sound.pause();
        return playing.delete(id);
    };
    io.playing=id=>playing.has(id);
    io.volume=(id,v)=>{if (playing.has(id)) {playing.get(id).level=v;mix();}};
    io.pitch=(id,v)=>{if (playing.has(id)) playing.get(id).sound.playbackRate=Math.max(0.25,Math.min(4,v));};
    io.setBus=(bus,v)=>{volumes.set(bus,clamp(v));mix();};
    io.bus=bus=>volumes.get(bus)??1;
    io.mute=(bus,v)=>{if (v) muted.add(bus);else muted.delete(bus);mix();};
    io.muted=bus=>muted.has(bus);
    let unlocked=false;
    io.play=(uri,options={})=>{
        if (!Object.hasOwn(game.sounds,uri)) return false;
        const sound=new Audio(game.sounds[uri]);
        sound.loop=!!options.loop;
        const id=next++;
        sound.playbackRate=Math.max(0.25,Math.min(4,options.pitch??1));
        sound.preservesPitch=false;
        playing.set(id,{sound,bus:options.bus||"Effects",level:options.volume??1});
        mix();
        const forget=()=>playing.delete(id);
        sound.onended=sound.onerror=forget;
        sound.play().catch(forget);
        return id;
    };
    // Browsers require a real gesture before autoplay. Start only once, on that gesture.
    const unlock=()=>{
        if (unlocked) return;
        unlocked=true;
        for (const e of io.entities) {
            const c=e.components.AudioSource;
            if (e.visible && c?.playOnStart) io.play(c.clip,c);
        }
    };
    addEventListener("pointerdown",unlock,{once:true});
    addEventListener("keydown",unlock,{once:true});
    document.addEventListener("visibilitychange",()=>{
        for (const [id,{sound}] of playing) {
            if (document.hidden) sound.pause();
            else sound.play().catch(()=>playing.delete(id));
        }
    });
}

function effects(io,ctx,loaded) {
    const popups=[], particles=[];
    io.popup=(x,y,text,opts)=>{
        popups.push({x,y,text,opts,age:0});
        if(popups.length>128) popups.shift();
    };
    const emitters=io.entities.filter(e=>e.components.ParticleEmitter2D);
    function emit(e,c,dt) {
        if (!e.visible || !c.emitting) {e.elapsed=0;return;}
        const fresh=!e.elapsed;
        e.elapsed=(e.elapsed||0)+dt;
        e.pending=(e.pending||0)+c.rate*dt;
        const count=Math.floor(e.pending)+(fresh?c.burst:0);
        e.pending%=1;
        if (e.elapsed>=c.duration) {
            e.elapsed=0;
            if (!c.loop) c.emitting=false;
        }
        let remaining=Math.min(count,c.maxParticles-(e.live||0),8192-particles.length);
        const random=(a,b)=>a+(b-a)*Math.random();
        for (; remaining>0; --remaining) {
            const angle=c.direction+e.angle+random(-c.spread,c.spread);
            const speed=random(c.speedMin,c.speedMax);
            particles.push({e,c,x:e.world.e,y:e.world.f,vx:Math.cos(angle)*speed,vy:Math.sin(angle)*speed,
                            age:0,life:random(c.lifetimeMin,c.lifetimeMax)});
            e.live=(e.live||0)+1;
        }
    }
    return view=>{
        const dt=io.dt;
        for (const e of emitters) emit(e,e.components.ParticleEmitter2D,dt);
        ctx.save();
        ctx.setTransform(view);
        for (let i=particles.length-1;i>=0;--i) {
            const p=particles[i], c=p.c;
            p.age+=dt;
            if (p.age>=p.life) {particles.splice(i,1);p.e.live--;continue;}
            const t=p.age/p.life, drag=Math.exp(-c.drag*dt);
            p.vx=(p.vx+c.gravity[0]*dt)*drag;p.vy=(p.vy+c.gravity[1]*dt)*drag;
            p.x+=dt*p.vx;p.y+=dt*p.vy;
            const size=c.startSize+(c.endSize-c.startSize)*t;
            const color=c.startColor.map((v,k)=>v+(c.endColor[k]-v)*t);
            ctx.globalCompositeOperation=c.additive?"lighter":"source-over";
            ctx.globalAlpha=Math.min(1,Math.max(0,color[3]));
            const img=loaded.get(c.texture);
            if (img) ctx.drawImage(img,p.x-size/2,p.y-size/2,size,size);
            else {ctx.fillStyle=rgb(color);ctx.beginPath();ctx.arc(p.x,p.y,Math.max(0,size/2),0,Math.PI*2);ctx.fill();}
        }
        ctx.restore();
        ctx.save();
        ctx.resetTransform();ctx.textAlign="center";
        for (let i=popups.length-1;i>=0;--i) {
            const p=popups[i], d=p.opts.duration||1;
            p.age+=dt;
            if (p.age>d) {popups.splice(i,1);continue;}
            const screen=view.transformPoint(p);
            ctx.font="bold "+Math.round((p.opts.size||32)*io.height/1080)+"px sans-serif";
            ctx.fillStyle=rgb(p.opts.color||[1,1,1]);
            ctx.globalAlpha=1-p.age/d;
            ctx.fillText(p.text,screen.x,screen.y-p.age*io.height*0.15);
        }
        ctx.restore();
    };
}
function rgb(c) {return "rgb("+c.slice(0,3).map(v=>Math.round(255*v)).join(",")+")";}

(async () => {
    const canvas=document.querySelector("canvas");
    const ctx=canvas.getContext("2d");
    const game=window.agrGame;
    const {name,entities,images,scripts}=game;
    document.title=name;
    const loaded=new Map(), byId=new Map(), fonts=new Map(), tinted=new Map();
    await Promise.all(Object.entries(images).map(async ([uri,path])=>{
        const image=new Image();
        image.src=path;
        await image.decode();
        loaded.set(uri,image);
    }));
    await Promise.all(Object.entries(game.fonts).map(async ([uri,path],i)=>{
        const id="AGRFont"+i;
        try {
            const face=await new FontFace(id,"url("+path+")").load();
            document.fonts.add(face);
            fonts.set(uri,id);
        } catch {console.warn("Falling back to system font for",uri);}
    }));
    function texture(uri,color) {
        const img=loaded.get(uri);
        if (!img || (color[0]===1 && color[1]===1 && color[2]===1)) return img;
        const key=uri+rgb(color);
        if (tinted.has(key)) return tinted.get(key);
        const tmp=document.createElement("canvas");
        tmp.width=img.width;tmp.height=img.height;
        const g=tmp.getContext("2d");
        g.drawImage(img,0,0);
        g.globalCompositeOperation="multiply";g.fillStyle=rgb(color);g.fillRect(0,0,tmp.width,tmp.height);
        g.globalCompositeOperation="destination-in";g.drawImage(img,0,0);
        if (tinted.size>=32) tinted.delete(tinted.keys().next().value);
        tinted.set(key,tmp);
        return tmp;
    }
    for (const entity of entities) {
        const c=entity.components;
        if (!c.Transform || byId.has(entity.id)) throw Error("Invalid entity "+entity.id);
        byId.set(entity.id,entity);
        entity.children=[];
        const q=c.Transform.rotation;
        entity.angle=Math.atan2(2*(q[3]*q[2]+q[0]*q[1]),1-2*(q[1]*q[1]+q[2]*q[2]));
        entity.active=c.State?.active!==false;
        entity.name=c.Name?.name || "";
        entity.props=JSON.parse(c.Script?.properties || "{}");
        entity.source=c.Script?.enabled===false?"":scripts[c.Script?.script];
    }
    for (const e of entities) byId.get(e.parent)?.children.push(e);
    const camera=entities.find(e=>e.components.Camera && e.components.Camera.primary!==false);
    const settings=camera.components.Camera;
    const sprites=entities.filter(e=>e.components.SpriteRenderer);
    sprites.sort((a,b)=>{
        const x=a.components.SpriteRenderer,y=b.components.SpriteRenderer;
        return x.sortingLayer-y.sortingLayer || x.orderInLayer-y.orderInLayer;
    });
    function updateWorld(entity) {
        let w=new DOMMatrix(), active=true;
        const chain=[];
        for (let e=entity;e;e=byId.get(e.parent)) {
            if (chain.length>=entities.length) throw Error("Cyclic scene hierarchy");
            chain.push(e);
        }
        entity.factor=null;
        for (const e of chain.reverse()) {
            const t=e.components.Transform;
            active=active && e.active;
            w.translateSelf(t.position[0],t.position[1]).rotateSelf(e.angle*180/Math.PI).scaleSelf(t.scale[0],t.scale[1]);
            if (e.components.Parallax) entity.factor=e.components.Parallax.factor;
        }
        entity.world=w;
        entity.visible=active;
    }
    const dict=()=>Object.create(null);
    const io=window.agrWeb={entities,down:dict(),pressed:dict(),released:dict(),events:[],mouse:false,x:0,y:0,touch:false,total:0};
    io.container=array=>array?[]:dict();
    io.keys=Object.keys;
    io.isArray=Array.isArray;
    io.now=()=>Math.floor(Date.now()/1000);
    io.source=uri=>Object.hasOwn(scripts,uri)?scripts[uri]:undefined;
    io.vibrate=seconds=>!!navigator.vibrate?.(Math.min(1000,Math.max(0,seconds*1000)));
    const field=(id,c,k)=>{
        const comps=byId.get(id)?.components;
        if (!comps || !Object.hasOwn(comps,c) || !Object.hasOwn(comps[c],k)) throw Error("Unknown field "+c+"."+k);
        return comps[c];
    };
    io.getField=(id,c,k)=>field(id,c,k)[k];
    io.setField=(id,c,k,value)=>{
        const component=field(id,c,k);
        if (c==="ParticleEmitter2D" && k==="emitting" && value) byId.get(id).elapsed=0;
        component[k]=value;
        return true;
    };
    connectStorage(io,game);
    connectAudio(io,game);
    const overlay=createOverlay(io,ctx,texture,fonts);
    const drawEffects=effects(io,ctx,loaded);
    function key(e) {
        const name=({Enter:"Return",ShiftLeft:"LeftShift",ControlLeft:"LeftCtrl"})[e.code]||e.code.replace(/^(Key|Digit|Arrow)/,"");
        if (e.type==="keydown") {
            if (!io.down[name]) io.pressed[name]=true;
            io.down[name]=true;
        } else {io.released[name]=true;io.down[name]=false;}
        if (e.code.startsWith("Arrow") || name==="Space") e.preventDefault();
    }
    addEventListener("keydown",key);
    addEventListener("keyup",key);
    addEventListener("blur",()=>{io.down=dict();io.mouse=io.touch=false;overlay.pointer("cancel");});
    canvas.onpointermove=e=>{if(e.isPrimary){io.x=e.clientX;io.y=e.clientY;}};
    canvas.onpointerdown=e=>{
        if (!e.isPrimary || e.button!==0) return;
        canvas.setPointerCapture(e.pointerId);
        canvas.onpointermove(e);
        io.touch=e.pointerType==="touch";io.mouse=io.clicked=true;
        overlay.pointer("down");
    };
    canvas.onpointerup=canvas.onpointercancel=e=>{
        if (!e.isPrimary) return;
        canvas.onpointermove(e);io.mouse=io.touch=false;
        overlay.pointer(e.type==="pointerup"?"up":"cancel");
    };
    const resize=()=>{canvas.width=io.width=innerWidth;canvas.height=io.height=innerHeight;};
    resize();addEventListener("resize",resize);
    function projection() {
        const w=canvas.width,h=canvas.height;
        const size=settings.orthographicSize,fixedWidth=size*settings.referenceAspect*h/w;
        const half=({FixedWidth:fixedWidth,FitInside:Math.max(size,fixedWidth),Crop:Math.min(size,fixedWidth)})[settings.scaleMode] || size;
        return new DOMMatrix().translate(w/2,h/2).scale(h/(2*half),-h/(2*half)).multiply(camera.world.inverse());
    }
    io.worldPoint=(x,y)=>projection().inverse().transformPoint({x,y});
    const update=fengari.load(game.api)();
    addEventListener("pagehide",e=>{if(!e.persisted) update("close");io.flush();});
    let last=performance.now();
    function draw(time) {
        try {
            io.dt=Math.min(0.1,Math.max(0,(time-last)/1000));
            last=time;io.total+=io.dt;
            entities.forEach(updateWorld);
            overlay.rebuild();
            update();
            io.pressed=dict();io.released=dict();io.clicked=false;io.events.length=0;
            entities.forEach(updateWorld);
            ctx.resetTransform();
            ctx.fillStyle=rgb(settings.clearColor);ctx.fillRect(0,0,canvas.width,canvas.height);
            const view=projection();
            for (const e of sprites) {
                const s=e.components.SpriteRenderer;
                if (!e.visible || !s.visible) continue;
                const f=e.factor;
                const base=f?view.translate(camera.world.e*(1-f[0]),camera.world.f*(1-f[1])):view;
                ctx.setTransform(base.multiply(e.world));
                ctx.globalAlpha=s.color[3];
                const [sx,sy]=s.size,[px,py]=s.pivot,[u,v,du,dv]=s.uvRect;
                ctx.translate(-px*sx,(1-py)*sy);
                ctx.scale(sx,-sy);
                ctx.translate(s.flipX?1:0,s.flipY?1:0);ctx.scale(s.flipX?-1:1,s.flipY?-1:1);
                const image=texture(s.texture,s.color);
                if (image) {
                    ctx.imageSmoothingEnabled=!s.pixelArt;
                    ctx.drawImage(image,u*image.width,v*image.height,du*image.width,dv*image.height,0,0,1,1);
                } else {ctx.fillStyle=rgb(s.color);ctx.fillRect(0,0,1,1);}
                ctx.globalAlpha=1;
            }
            drawEffects(view);
            overlay.draw();
            requestAnimationFrame(draw);
        } catch (error) {reportErrorToPlayer(error);}
    }
    requestAnimationFrame(draw);
})().catch(reportErrorToPlayer);
function reportErrorToPlayer(error) {
    const output=document.querySelector("pre");
    output.textContent=String(error);
    output.hidden=false;
    console.error(error);
}
