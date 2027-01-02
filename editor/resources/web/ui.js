"use strict";
// UIRect uses a top-left origin, while world-space sprites use Y up.
function createOverlay(io, ctx, texture, fonts) {
    const canvases = io.entities.filter(e => e.components.UICanvas)
        .sort((a,b) => a.components.UICanvas.sortOrder - b.components.UICanvas.sortOrder);
    const rgba = c => "rgba(" + c.slice(0,3).map(v=>Math.round(255*v)).join(",") + "," + c[3] + ")";
    let controls=[], pressed=null;

    function layout(e, parent, scale, button) {
        if (!e.visible) return;
        const c=e.components, r=c.UIRect;
        const rect={...parent};
        if (r && !c.UICanvas) {
            for (let i=0;i<2;++i) {
                const pos=i?"y":"x", len=i?"h":"w";
                const offset=r.position[i]-r.pivot[i]*r.size[i];
                rect[pos]+=r.anchorMin[i]*parent[len]+offset*scale;
                rect[len]=Math.max(0,(r.anchorMax[i]-r.anchorMin[i])*parent[len]+r.size[i]*scale);
            }
        }
        if (c.UIButton) button=e;
        if (r) {
            e.rect=rect;
            controls.push({e,rect,scale,button});
        }
        for (const child of e.children) layout(child,rect,scale,button);
    }
    function rebuild() {
        controls=[];
        for (const e of canvases) {
            const c=e.components.UICanvas;
            const [w,h]=c.referenceResolution;
            const scale=c.scaleMode==="ConstantPixelSize" ? c.pixelScale :
                (io.width/Math.max(1,w))**(1-c.match)*(io.height/Math.max(1,h))**c.match;
            layout(e,{x:0,y:0,w:io.width,h:io.height},scale,null);
        }
        io.overUI=!!hit();
    }
    function hit() {
        for (let i=controls.length-1;i>=0;--i) {
            const {rect:r,e,button}=controls[i];
            if (io.x<r.x || io.x>=r.x+r.w || io.y<r.y || io.y>=r.y+r.h) continue;
            if (button) return button;
            if (e.components.UIImage?.blocksPointer && e.components.UIImage.color[3]>0) return e;
        }
        return null;
    }
    function pointer(phase) {
        const over=hit();
        if (phase==="down") {pressed=over;return;}
        const b=over?.components.UIButton;
        if (phase==="up" && pressed===over && b?.interactable && b.message) {
            io.events.push({sender:over.id,target:b.target||over.id,message:b.message});
        }
        pressed=null;
    }
    function label(t,r,scale) {
        const text=t.localizationKey?io.tr(t.localizationKey):t.text;
        if (!text || !r.w || !r.h) return;
        const size=Math.max(1,t.fontSize*scale), lineHeight=size*1.17*t.lineSpacing;
        ctx.font=size+"px "+(fonts.get(t.font)||"sans-serif");
        ctx.textBaseline="middle";
        ctx.textAlign=t.hAlign==="Center"?"center":t.hAlign==="Right"?"right":"left";
        const x=r.x+(ctx.textAlign==="center"?r.w/2:ctx.textAlign==="right"?r.w:0);
        const lines=[];
        for (const part of String(text).split("\n")) {
            if (!t.wrap || ctx.measureText(part).width<=r.w) {lines.push(part);continue;}
            let line="";
            for (const word of part.split(" ")) {
                const next=line?line+" "+word:word;
                if (line && ctx.measureText(next).width>r.w) {lines.push(line);line=word;}
                else line=next;
            }
            lines.push(line);
        }
        const rest=r.h-lineHeight*lines.length;
        let y=r.y+lineHeight/2+(t.vAlign==="Middle"?rest/2:t.vAlign==="Bottom"?rest:0);
        ctx.fillStyle=rgba(t.color);
        if (t.shadowColor) {
            ctx.shadowColor=rgba(t.shadowColor);
            ctx.shadowOffsetX=scale*t.shadowOffset[0];
            ctx.shadowOffsetY=scale*t.shadowOffset[1];
        }
        for (const line of lines) {
            if (t.outlineSize>0) {
                ctx.lineWidth=2*t.outlineSize*scale;
                ctx.strokeStyle=rgba(t.outlineColor);
                ctx.strokeText(line,x,y,r.w);
            }
            ctx.fillText(line,x,y,r.w);
            y+=lineHeight;
        }
    }
    function draw() {
        rebuild();
        ctx.resetTransform();
        const hover=hit();
        ctx.canvas.style.cursor=hover?.components.UIButton?.interactable?"pointer":"default";
        for (const {e,rect:r,scale} of controls) {
            const {UIImage:img,UIText:text,UIButton:b}=e.components;
            ctx.save();
            if (img) {
                const tint=!b?null:!b.interactable?b.disabledColor:pressed===e?b.pressedColor:hover===e?b.hoverColor:b.normalColor;
                const color=tint?img.color.map((v,i)=>v*tint[i]):img.color;
                if (img.cornerRadius>0) {
                    ctx.beginPath();ctx.roundRect(r.x,r.y,r.w,r.h,img.cornerRadius*scale);ctx.clip();
                }
                const source=texture(img.texture,color);
                if (source) {
                    let {x,y,w,h}=r;
                    if (img.preserveAspect) {
                        const ratio=Math.min(w/source.width,h/source.height);
                        w=source.width*ratio;h=source.height*ratio;
                        x+=(r.w-w)/2;y+=(r.h-h)/2;
                    }
                    ctx.globalAlpha=Math.min(1,color[3]);
                    ctx.imageSmoothingEnabled=!img.pixelArt;
                    ctx.drawImage(source,x,y,w,h);
                    ctx.globalAlpha=1;
                } else {ctx.fillStyle=rgba(color);ctx.fillRect(r.x,r.y,r.w,r.h);}
            }
            if (text) label(text,r,scale);
            ctx.restore();
        }
    }
    return {pointer,rebuild,draw};
}
