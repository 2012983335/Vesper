// Integration regression. Run against an E-drive test copy with a scene selected as current.
// Requires Playwright (NODE_PATH may point at an existing tools installation) and running WE.
let chromium;
try{({chromium}=require('playwright'));}
catch(error){if(error.code!=='MODULE_NOT_FOUND')throw error;({chromium}=require('../../.build/node_modules/playwright'));}
const {execFileSync}=require('node:child_process');
const assert=require('node:assert/strict'),fs=require('node:fs');
const [endpoint,webTheme,output]=process.argv.slice(2);
if(!endpoint||!webTheme)throw new Error('Usage: node tools/test-scene-preview.cjs <CDP URL> <web-theme-id> [results.json]');
function engine(){
  const rows=JSON.parse(execFileSync('powershell.exe',['-NoProfile','-Command',"Get-Process wallpaper64 | Select-Object Id,Responding,WorkingSet | ConvertTo-Json -Compress"],{encoding:'utf8'}));
  return (Array.isArray(rows)?rows:[rows]).sort((a,b)=>b.WorkingSet-a.WorkingSet)[0];
}
async function motion(p,selector){return p.locator(selector).evaluate(async e=>{
  const c=document.createElement('canvas');c.width=96;c.height=54;const x=c.getContext('2d',{willReadFrequently:true});const hashes=[];
  for(let i=0;i<6;i++){
    x.drawImage(e,0,0,96,54);const a=x.getImageData(0,0,96,54).data;let sum=0;
    for(let j=0;j<a.length;j+=4)sum=(sum+a[j]*13+a[j+1]*7+a[j+2]*3)>>>0;
    hashes.push(sum);await new Promise(r=>setTimeout(r,400));
  }return {unique:new Set(hashes).size,hashes};
});}
(async()=>{
  const before=engine(), b=await chromium.connectOverCDP(endpoint);
  const p=b.contexts()[0].pages()[0];p.setDefaultTimeout(45000);
  try {
    assert.match(await p.locator('body').innerText(),/sandbox|沙盒/i,'Do not run this interaction test on the installed user library.');
    await p.evaluate(()=>chrome.webview.postMessage({op:'window',action:'restore'}));
    const report={before,previews:[]};
    await p.waitForFunction(()=>document.querySelector('.hero .shot img:nth-of-type(2)')?.src.startsWith('blob:'));
    report.hero=await motion(p,'.hero .shot img:nth-of-type(2)');assert(report.hero.unique>1);
    const card=p.locator(`article[data-theme="${webTheme}"]`);
    await card.hover();
    await p.waitForFunction(id=>document.querySelector(`article[data-theme="${id}"] .thumb img:nth-of-type(2)`)?.src.startsWith('blob:'),webTheme);
    report.webHover=await motion(p,`article[data-theme="${webTheme}"] .thumb img:nth-of-type(2)`);assert(report.webHover.unique>1);
    await p.mouse.move(300,90);
    for(const kind of ['scene','web','scene']) {
      if(kind==='web'){
        await card.hover();await card.locator('button[aria-haspopup="menu"]').click();
        await p.getByRole('menuitem',{name:/预览锁屏|Preview lock screen/i}).click();
      }else await p.getByRole('button',{name:/^预览锁屏$|^Preview lock screen$/i}).click();
      await p.locator('canvas.shared-scene').waitFor();
      // Simulate a burst of viewport changes, so stale consumers must cancel before spawning.
      for(const width of [1280,1360,1440,1520,1600]){await p.setViewportSize({width,height:900});await p.waitForTimeout(35);}
      await p.setViewportSize({width:1920,height:1080});await p.waitForTimeout(6000);
      const frames=await motion(p,'canvas.shared-scene'), e=engine();
      assert(frames.unique>1,`${kind} full preview is frozen`);assert.equal(e.Id,before.Id);assert(e.Responding);
      report.previews.push({kind,frames,engine:e});console.log(kind,frames.unique,e);
      await p.keyboard.press('Escape');await p.locator('.hero').waitFor();await p.waitForTimeout(1500);
    }
    await p.evaluate(()=>chrome.webview.postMessage({op:'window',action:'close'}));
    await new Promise(r=>setTimeout(r,2500));report.after=engine();assert.equal(report.after.Id,before.Id);assert(report.after.Responding);
    if(output)fs.writeFileSync(output,JSON.stringify(report,null,2));console.log('Scene/Web preview lifecycle regression passed.');
  }finally{await b.close();}
})().catch(e=>{console.error(e);process.exit(1);});
