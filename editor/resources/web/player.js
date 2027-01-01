"use strict";
(async () => {
    const canvas = document.querySelector("canvas");
    const ctx = canvas.getContext("2d");
    const {name, entities, images, scripts} = window.agrGame;
    document.title = name;
    const loaded = new Map(), byId = new Map();
    await Promise.all(Object.entries(images).map(async ([uri, path]) => {
        const image = new Image();
        image.src = path;
        await image.decode();
        loaded.set(uri, image);
    }));
    for (const entity of entities) {
        const c = entity.components;
        if (!c.Transform || byId.has(entity.id)) throw Error("Invalid entity " + entity.id);
        byId.set(entity.id, entity);
        const q = c.Transform.rotation;
        entity.angle = Math.atan2(2*(q[3]*q[2]+q[0]*q[1]), 1-2*(q[1]*q[1]+q[2]*q[2]));
        entity.active = c.State?.active !== false;
        entity.name = c.Name?.name || "";
        entity.props = JSON.parse(c.Script?.properties || "{}");
        entity.source = c.Script?.enabled === false ? "" : scripts[c.Script?.script];
    }
    const camera = entities.find(e => e.components.Camera && e.components.Camera.primary !== false);
    const settings = camera.components.Camera;
    const sprites = entities.filter(e => e.components.SpriteRenderer);
    sprites.sort((a,b) => {
        const x = a.components.SpriteRenderer, y = b.components.SpriteRenderer;
        return x.sortingLayer-y.sortingLayer || x.orderInLayer-y.orderInLayer;
    });
    function updateWorld(entity) {
        let w = new DOMMatrix(), active = true;
        const chain = [];
        for (let e = entity; e; e = byId.get(e.parent)) {
            if (chain.length >= entities.length) throw Error("Cyclic scene hierarchy");
            chain.push(e);
        }
        for (const e of chain.reverse()) {
            const t = e.components.Transform;
            active = active && e.active;
            w.translateSelf(t.position[0],t.position[1]).rotateSelf(e.angle*180/Math.PI).scaleSelf(t.scale[0],t.scale[1]);
        }
        entity.world = w;
        entity.visible = active;
    }
    const dict = () => Object.create(null);
    const io = window.agrWeb = {entities,down:dict(),pressed:dict(),released:dict(),mouse:false,x:0,y:0,touch:false};
    function key(e) {
        const name = ({Enter:"Return",ShiftLeft:"LeftShift",ControlLeft:"LeftCtrl"})[e.code] || e.code.replace(/^(Key|Digit|Arrow)/,"");
        if (e.type==="keydown") {
            if (!io.down[name]) io.pressed[name]=true;
            io.down[name]=true;
        } else { io.released[name]=true; io.down[name]=false; }
        if (e.code.startsWith("Arrow") || name==="Space") e.preventDefault();
    }
    addEventListener("keydown",key);
    addEventListener("keyup",key);
    addEventListener("blur",()=>{io.down=dict(); io.mouse=io.touch=false;});
    canvas.onpointermove = e => {io.x=e.clientX;io.y=e.clientY;};
    canvas.onpointerdown = e => {
        canvas.setPointerCapture(e.pointerId);
        canvas.onpointermove(e);
        io.touch=e.pointerType==="touch"; io.mouse=io.clicked=true;
    };
    canvas.onpointerup = canvas.onpointercancel = () => {io.touch=io.mouse=false;};
    const resize = () => {canvas.width=io.width=innerWidth; canvas.height=io.height=innerHeight;};
    resize(); addEventListener("resize",resize);
    // Each exported script gets its own AGR table and instance. No source interpolation.
    const update = fengari.load(`
local api = require("js").global.agrWeb
local objects, instances = {}, {}
local function flag(t,k) return t[k] == true end
local input = {
    keyDown=function(k) return flag(api.down,k) end,
    keyPressed=function(k) return flag(api.pressed,k) end,
    keyReleased=function(k) return flag(api.released,k) end,
    mousePosition=function() return api.x,api.y end,
    mouseDown=function(b) return b==0 and api.mouse end,
    mousePressed=function(b) return b==0 and api.clicked==true end,
    touchCount=function() return api.touch and 1 or 0 end,
    touch=function(i) if api.touch and i==1 then return api.x,api.y,api.clicked and "began" or "moved" end end
}
function input.axis(k)
    local horizontal=k=="horizontal"
    if not horizontal and k~="vertical" then return 0 end
    return ((input.keyDown(horizontal and "Right" or "Up") or input.keyDown(horizontal and "D" or "W")) and 1 or 0)
          - ((input.keyDown(horizontal and "Left" or "Down") or input.keyDown(horizontal and "A" or "S")) and 1 or 0)
end
local agr={input=input,screen={size=function() return api.width,api.height end},log=print, warn=print}
function agr.find(name) return objects[name] end
for i=0,api.entities.length-1 do
    local e=api.entities[i]
    local t=e.components.Transform
    local o={}
    objects[e.name]=o
    function o:name() return e.name end
    function o:position() return t.position[0],t.position[1],t.position[2] end
    function o:setPosition(x,y,z) t.position[0],t.position[1],t.position[2]=x,y,z or t.position[2] end
    function o:translate(x,y,z) self:setPosition(t.position[0]+x,t.position[1]+y,t.position[2]+(z or 0)) end
    function o:scale() return t.scale[0],t.scale[1],t.scale[2] end
    function o:setScale(x,y,z) t.scale[0],t.scale[1],t.scale[2]=x,y or x,z or x end
    function o:rotation() return 0,0,math.deg(e.angle) end
    function o:setRotation(x,y,z) e.angle=math.rad(z) end
    function o:rotate(x,y,z) e.angle=e.angle+math.rad(z) end
    function o:setActive(a) e.active=a end
    function o:isActive() return e.active end
    if e.source and e.source~="" then
        local env={agr=agr,math=math,string=string,table=table,ipairs=ipairs,pairs=pairs,select=select,
                   tostring=tostring,tonumber=tonumber,assert=assert,error=error,type=type,print=print}
        local fn,err=load(e.source,"@"..e.components.Script.script,"t",env)
        assert(fn,err)
        local instance=assert(fn(),"Expected a Lua component")
        instance.entity=o
        for key,prop in pairs(instance.properties or {}) do
            local value=e.props[key]
            if value==nil then
                if type(prop)=="table" then value=prop.default else value=prop end
            end
            instance[key]=value
        end
        instances[#instances+1]={entity=e,script=instance}
    end
end
return function()
    for _,item in ipairs(instances) do
        if item.entity.visible then
            local script=item.script
            if not item.started then
                item.started=true
                if script.onStart then script:onStart() end
            end
            if script.onUpdate then script:onUpdate(api.dt) end
        end
    end
end
`)();
    const rgb = color => "rgb(" + color.slice(0,3).map(v=>Math.round(255*v)).join(",") + ")";
    let last = performance.now();
    function draw(time) {
        try {
            io.dt=Math.min(0.1,Math.max(0,(time-last)/1000));
            last=time;
            entities.forEach(updateWorld);
            update();
            io.pressed=dict();io.released=dict();io.clicked=false;
            entities.forEach(updateWorld);
            const w=canvas.width,h=canvas.height;
            const size=settings.orthographicSize, fixedWidth=size*settings.referenceAspect*h/w;
            const half=({FixedWidth:fixedWidth,FitInside:Math.max(size,fixedWidth),Crop:Math.min(size,fixedWidth)})[settings.scaleMode] || size;
            const zoom=h/(2*half);
            ctx.resetTransform();
            ctx.fillStyle=rgb(settings.clearColor);ctx.fillRect(0,0,w,h);
            const view = new DOMMatrix().translate(w/2,h/2).scale(zoom,-zoom).multiply(camera.world.inverse());
            for (const e of sprites) {
                const s=e.components.SpriteRenderer;
                if (!e.visible || !s.visible) continue;
                ctx.setTransform(view.multiply(e.world));
                ctx.globalAlpha=s.color[3];
                const [sx,sy]=s.size, [px,py]=s.pivot, [u,v,du,dv]=s.uvRect;
                ctx.translate(-px*sx,(1-py)*sy);
                ctx.scale(sx,-sy);
                ctx.translate(s.flipX?1:0,s.flipY?1:0);ctx.scale(s.flipX?-1:1,s.flipY?-1:1);
                const image=loaded.get(s.texture);
                if (image) {
                    ctx.imageSmoothingEnabled=!s.pixelArt;
                    ctx.drawImage(image,u*image.width,v*image.height,du*image.width,dv*image.height,0,0,1,1);
                } else {ctx.fillStyle=rgb(s.color);ctx.fillRect(0,0,1,1);}
                ctx.globalAlpha=1;
            }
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
