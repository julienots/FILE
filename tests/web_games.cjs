// Play the exported games with the original project scripts, from an isolated static origin.
const assert=require("node:assert/strict");
const path=require("node:path");
const {chromium}=require("playwright-core");

async function test() {
    const browser=await chromium.launch({executablePath:process.env.AGR_CHROMIUM,headless:true});
    try {
        const page=await browser.newPage({viewport:{width:960,height:540},hasTouch:true,locale:"fr-FR"});
        const errors=[];
        page.on("pageerror",err=>errors.push(err.message));
        await page.route("**/*",route=>{
            const url=new URL(route.request().url());
            if (url.origin!=="http://agr.test" || !/^\/(Cards|Idle|Probe)\/web\/[\w-]+\.[\w]+$/.test(url.pathname))
                return route.abort();
            return route.fulfill({path:path.resolve(process.argv[2],url.pathname.slice(1))});
        });
        const clean=async()=>{
            assert.equal(await page.locator("pre").textContent(),"");
            assert.deepEqual(errors,[]);
        };
        async function open(project) {
            await page.goto("http://agr.test/"+project+"/web/index.html");
            await page.waitForFunction(()=>window.agrWeb?.total>0 || document.querySelector("pre").textContent);
            await clean();
        }
        const label=name=>page.evaluate(n=>agrWeb.entities.find(e=>e.name===n).components.UIText.text,name);
        async function tap(name) {
            const p=await page.evaluate(n=>{
                const r=agrWeb.entities.find(e=>e.name===n&&e.visible).rect;
                return [r.x+r.w/2,r.y+r.h/2];
            },name);
            await page.touchscreen.tap(...p);
            await page.waitForFunction(()=>!agrWeb.events.length || document.querySelector("pre").textContent);
            await clean();
        }
        for (const n of [1,2]) {
            await open("Probe");
            assert.equal(await page.evaluate(()=>agrWeb.read("files","proof.txt")),String(n));
        }
        console.log("AGR Chromium: persistent counter 1 -> 2, nested array and boolean OK");
        await open("Cards");
        assert.match(await label("EnergyText"),/Énergie 3/);
        await tap("Card 1");
        assert.match(await label("EnergyText"),/Énergie [12]/);
        await tap("EndTurn");
        assert.match(await label("EnergyText"),/Énergie 3/);
        for (let turn=0;turn<40;++turn) {
            const done=await page.evaluate(()=>agrWeb.entities.find(e=>e.name==="Restart").visible);
            if (done) break;
            await tap("EndTurn");
        }
        assert.ok(await label("Message"));
        await tap("Restart");
        assert.equal(await label("Message"),"");
        await page.setViewportSize({width:1280,height:720});
        await page.waitForFunction(()=>agrWeb.width===1280);
        await tap("Card 2");
        assert.match(await label("EnergyText"),/Énergie [12]/);
        console.log("Cards: French labels, touch, hand, enemy turns, defeat, restart and resize OK");
        await page.setViewportSize({width:960,height:540});
        await open("Idle");
        await page.touchscreen.tap(305,270);
        await page.waitForFunction(()=>agrWeb.entities.find(e=>e.name==="Sparks").live>0);
        assert.match(await label("CrystalsText"),/^1 /);
        for (let i=0;i<15;i++) await page.touchscreen.tap(305,270);
        await tap("BuyMiner");
        await page.waitForFunction(()=>agrWeb.read("save","idle")?.owned.miner===1);
        await open("Idle");
        assert.match(await label("Title"),/Mineur \(1\)/);
        assert.match(await label("RateText"),/^0\.5/);
        assert.equal(await page.evaluate(()=>agrWeb.read("save","campaign")),undefined);
        await clean();
        console.log("Idle: world touch, particles, 16 taps, purchase, restored miner and isolated saves OK");
    } finally {await browser.close();}
}
test().catch(error=>{console.error(error);process.exitCode=1;});
