const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path');
const {chromium}=require('../../.build/node_modules/playwright');
const esbuild=require('../app/web/node_modules/esbuild');
const root=path.resolve(__dirname,'..'),work=fs.mkdtempSync(path.join(root,'.tmp/properties-ui-'));
esbuild.buildSync({stdin:{contents:`import React from 'react';import {createRoot} from 'react-dom/client';import {RainmeterProperties} from './src/editor/RainmeterProperties';

createRoot(document.getElementById('root')).render(<RainmeterProperties id="test" properties={[
{key:'FFTSize',value:'2048',type:'select',choices:'256|512|1024|2048|3072|4096'},
{key:'ItemColor',value:'255,0,0,128:0|0,0,255,255:100',type:'gradient'},
{key:'Theme',value:'4',type:'select',choices:'0|1|2|3|4|5|6|7'},
{key:'Latitude',value:'40.7143528',type:'number',min:-90,max:90,step:0.000001},
{key:'APIKey',value:'0123456789abcdef0123456789abcdef',type:'secret'}]}/>);`,resolveDir:path.join(root,'app/web'),loader:'tsx'},bundle:true,jsx:'automatic',outfile:path.join(work,'ui.js')});
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
 try {
  const page=await browser.newPage({viewport:{width:900,height:600}});
  await page.addInitScript(()=>{window.sent=[];window.chrome={webview:{postMessage:m=>window.sent.push(m),addEventListener:()=>{},removeEventListener:()=>{}}};});
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.route('https://vesper.invalid/**',route=>route.request().url().endsWith('ui.js')?route.fulfill({path:path.join(work,'ui.js')}):route.fulfill({contentType:'text/html',body:'<div id="root"></div><script src="/ui.js"></script>'}));
  await page.goto('https://vesper.invalid');
  const selects=page.getByRole('combobox');await selects.first().selectOption('4096');
  assert((await page.evaluate(()=>window.sent)).some(m=>m.op==='setRainmeterProperty'&&m.key==='FFTSize'&&m.value==='4096'));
  await selects.nth(1).selectOption('2');
  assert((await page.evaluate(()=>window.sent)).some(m=>m.key==='Theme'&&m.value==='2'));
  await page.locator('input[type=number]').first().fill('64');
  assert((await page.evaluate(()=>window.sent)).some(m=>m.key==='ItemColor'&&m.value.includes('255,0,0,64:0')));
  assert.equal(page.locator('input[type=color]')?await page.locator('input[type=color]').count():0,2);
  const secret=page.locator('input[type=password]');assert.equal(await secret.count(),1);
  assert(!(await page.locator('body').innerText()).includes('0123456789abcdef0123456789abcdef'));
  await secret.fill('fedcba9876543210fedcba9876543210');await secret.press('Tab');
  assert((await page.evaluate(()=>window.sent)).some(m=>m.key==='APIKey'&&m.value==='fedcba9876543210fedcba9876543210'));
  await page.screenshot({path:path.join(work,'properties.png')});
  assert.deepEqual(errors,[]);console.log('PASS native property commands, choices and alpha editor',work);
 } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
