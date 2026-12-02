// Headless interaction checks. Metadata comes from the production reader; pictures are real captured skin frames.
// This does not claim to test the native file picker, private workers, or the Windows lock desktop.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {execFileSync}=require('node:child_process');
const {chromium}=require('../../.build/node_modules/playwright');
const root=path.resolve(__dirname,'..'),work=path.join(root,'.tmp','rainmeter-catalog-ui-'+Date.now());
fs.mkdirSync(work,{recursive:true});const scan=path.join(work,'scan');fs.mkdirSync(scan);
const source=process.argv[2];assert(source,'Pass the original Refract RMSKIN');
const originals=JSON.parse(execFileSync(path.join(root,'build/custom/bin/rainmeter_catalog.exe'),[path.resolve(source),scan,'--json'],{encoding:'utf8'}));
fs.writeFileSync(path.join(work,'originals.json'),JSON.stringify(originals,null,2));
const frames=path.resolve(process.argv[3]||path.join(root,'.tmp/audit-20261201/Refract-final'));
const assets=path.join(root,'build/custom/app/web');
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
 try {
  const context=await browser.newContext({viewport:{width:1240,height:800}});
  await context.addInitScript(()=>{
   const bus=new EventTarget();window._nativeBus=bus;window.sent=[];
   window.chrome=window.chrome||{};window.chrome.webview={
    postMessage:m=>window.sent.push(m),addEventListener:(...a)=>bus.addEventListener(...a),removeEventListener:(...a)=>bus.removeEventListener(...a),
   };
  });
  let imageRequests=0;const page=await context.newPage();const pageErrors=[];page.on('pageerror',error=>pageErrors.push(error.message));
  await context.route('https://vesper.invalid/**',async route=>{
   const name=new URL(route.request().url()).pathname.slice(1);
   if(name.startsWith('rainmeter-catalog/')) {
    const token=path.basename(name).split('.')[0],skin=originals.find(s=>s.token===token);assert(skin);
    if(name.endsWith('.json')) return route.fulfill({json:{state:'ready',diagnostic:skin.source.includes('CPU Visualizer')?'ERRO: Path shape has invalid parameters':''}});
    ++imageRequests;return route.fulfill({contentType:'image/bmp',body:fs.readFileSync(path.join(frames,skin.index+'.bmp'))});
   }
   return route.fulfill({path:path.join(assets,name||'index.html')});
  });
  await page.goto('https://vesper.invalid/index.html');await page.waitForFunction(()=>window.sent.some(m=>m.op==='ready'));
  await page.evaluate(()=>window._nativeBus.dispatchEvent(new MessageEvent('message',{data:{type:'environment',lang:'zh-Hans',setupPending:false,
    others:[],monitors:[],fonts:[],devices:[],hasBattery:false,version:'test',importable:{}}})));
  await page.evaluate(originals=>window._nativeBus.dispatchEvent(new MessageEvent('message',{data:{type:'rainmeter',originals,skins:[],skipped:0,rejected:[]}})),originals);
  const dialog=page.getByRole('dialog'),category=dialog.getByRole('combobox',{name:'组件分类'});
  await dialog.locator('.rm-stage img').waitFor();
  if (originals.some(item=>item.layoutActive)) {
   await dialog.getByRole('button',{name:'导入整套',exact:true}).click();
   const request=await page.evaluate(()=>window.sent.find(m=>m.op==='saveOriginalRainmeter'&&m.layout));
   assert(request,'Layout button must dispatch the production command');
  }

  await dialog.getByRole('note').filter({hasText:'未检测到电池'}).waitFor();
  await category.selectOption('clock');
  await dialog.locator('.rm-item').filter({hasText:'大号时钟'}).click();
  await dialog.locator('.rm-variant select').selectOption({label:'24 小时制'});
  const chosen=Number(await dialog.locator('.rm-variant select').inputValue());
  assert.match(originals[chosen].source,/24hr\.ini$/);
  // Re-clicking, switching groups, and filtering must not reset the chosen variant.
  await dialog.locator('.rm-item').filter({hasText:'大号时钟'}).click();
  assert.equal(Number(await dialog.locator('.rm-variant select').inputValue()),chosen);
  await dialog.locator('.rm-item').filter({hasText:'小号时钟'}).click();
  await dialog.locator('.rm-item').filter({hasText:'大号时钟'}).click();
  assert.equal(Number(await dialog.locator('.rm-variant select').inputValue()),chosen);
  await category.selectOption('system');await category.selectOption('clock');
  await dialog.locator('.rm-item').filter({hasText:'大号时钟'}).click();
  assert.equal(Number(await dialog.locator('.rm-variant select').inputValue()),chosen);
  await page.waitForFunction(()=>document.querySelector('.rm-stage img')?.naturalHeight===160);
  await page.evaluate(()=>{
   window._previewHidden=true;
   Object.defineProperty(document,'hidden',{configurable:true,get:()=>window._previewHidden});
   document.dispatchEvent(new Event('visibilitychange'));
  });
  assert.deepEqual(await page.evaluate(()=>window.sent.findLast(m=>m.op==='rainmeterCatalog').indices),[]);
  await page.evaluate(()=>{window._previewHidden=false;document.dispatchEvent(new Event('visibilitychange'));});
  assert((await page.evaluate(()=>window.sent.findLast(m=>m.op==='rainmeterCatalog').indices)).includes(chosen));
  await page.screenshot({path:path.join(work,'clock.png')});
  await page.setViewportSize({width:960,height:640});
  const surface=await dialog.boundingBox();assert(surface.x>=0 && surface.y>=0 && surface.x+surface.width<=960 && surface.y+surface.height<=640);
  const addBounds=await dialog.getByRole('button',{name:'添加到主题',exact:true}).boundingBox();
  assert(addBounds.y+addBounds.height<=640,'Primary action must remain visible at minimum window size');
  await page.screenshot({path:path.join(work,'minimum-size.png')});
  await page.emulateMedia({colorScheme:'dark'});await page.waitForTimeout(250);await page.screenshot({path:path.join(work,'dark.png')});
  await page.emulateMedia({colorScheme:'light'});await page.setViewportSize({width:1240,height:800});
  assert.equal(await category.locator('option[value=settings]').count(),0,'Settings windows must not be listed as widgets');
  await dialog.getByText('皮肤设置位于组件属性中，未映射的选项暂不可编辑',{exact:true}).waitFor();
  await category.selectOption('system');await dialog.locator('.rm-item').filter({hasText:'CPU 动态图表'}).click();
  await dialog.locator('.rm-warning').waitFor();
  await dialog.getByRole('searchbox').fill('不存在的组件');await dialog.getByText('没有找到匹配的组件',{exact:true}).waitFor();
  assert.equal(await dialog.getByRole('button',{name:'添加到主题',exact:true}).count(),0);
  await dialog.getByRole('searchbox').fill('');await dialog.locator('.rm-item').first().waitFor();
  await category.selectOption('clock');await dialog.locator('.rm-item').filter({hasText:'大号时钟'}).click();
  await dialog.getByRole('button',{name:'添加到主题',exact:true}).click();
  const save=await page.evaluate(()=>window.sent.findLast(m=>m.op==='saveOriginalRainmeter'));
  assert.equal(save.index,chosen);assert.equal(save.name,'大号时钟 · 24 小时制');
  await dialog.getByRole('button',{name:'取消',exact:true}).click();await dialog.waitFor({state:'detached'});
  const afterClose=imageRequests;await page.waitForTimeout(1200);assert.equal(imageRequests,afterClose,'Preview requests must stop after closing');
  const messages=await page.evaluate(()=>window.sent);
  assert(messages.filter(m=>m.op==='rainmeterCatalog').every(m=>m.indices.length<=4));
  assert(messages.some(m=>m.op==='cancelRainmeter'));assert.deepEqual(pageErrors,[]);
  fs.writeFileSync(path.join(work,'messages.json'),JSON.stringify(messages,null,2));
  console.log('PASS: categories, remembered variants, matching frame size, error feedback, save label, request limit and close cleanup');
  console.log('Evidence:',work);
 } finally {await browser.close();}
})().catch(error=>{console.error(error);process.exitCode=1});
