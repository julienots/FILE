// Optional browser test for the Empty2D fixture in production.py.
const { chromium } = require("playwright-core");
const path = require("node:path");
const assert = require("node:assert/strict");

async function test() {
    const browser = await chromium.launch({ executablePath: process.env.AGR_CHROMIUM, headless: true });
    try {
        const page = await browser.newPage({ viewport: { width: 720, height: 405 }, hasTouch: true });
        const errors = [];
        page.on("pageerror", error => errors.push(error.message));
        // Local file URLs have opaque origins. Give the fixture a single origin
        // for the canvas pixel check without starting an external web server.
        await page.route("**/*", route => {
            const url = new URL(route.request().url());
            if (url.origin !== "http://agr.test" || !/^\/[\w.-]+\.(js|png|html)$/.test(url.pathname))
                return route.abort();
            return route.fulfill({ path: path.resolve(process.argv[2], url.pathname.slice(1)) });
        });
        await page.goto("http://agr.test/index.html");
        await page.waitForFunction(() => window.agrWeb?.entities?.[1].world || document.querySelector("pre").textContent);
        const alert = () => page.locator("pre").textContent();
        assert.equal(await alert(), "");
        const painted = await page.evaluate(() => {
            const ctx = document.querySelector("canvas").getContext("2d");
            return ctx.getImageData(310, 152, 100, 100).data.some((v, i) => i % 4 === 0 && v > 150);
        });
        assert.ok(painted, "No sprite visible in the camera");
        await page.keyboard.down("ArrowRight");
        await page.waitForFunction(() => agrWeb.entities[1].components.Transform.position[0] > 0.4);
        await page.keyboard.up("ArrowRight");
        const touch = await page.context().newCDPSession(page);
        await touch.send("Input.dispatchTouchEvent", { type: "touchStart", touchPoints: [{ x: 250, y: 200 }] });
        await page.waitForFunction(() => agrWeb.entities[1].components.Transform.position[1] > 0.07);
        await touch.send("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
        assert.equal(await alert(), "");
        assert.deepEqual(errors, []);
        console.log("Chromium rendered the sprite and ran Lua keyboard and touch handlers");
    } finally {
        await browser.close();
    }
}

test().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
