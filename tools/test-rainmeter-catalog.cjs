// Group the output of the production reader for original user packages, not invented skin rows.
const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path'),{execFileSync}=require('node:child_process');
const {buildSync}=require('../app/web/node_modules/esbuild');
const root=path.resolve(__dirname,'..'),work=path.join(root,'.tmp','catalog-test-'+Date.now());
fs.mkdirSync(work,{recursive:true});
const output=path.join(work,'catalog.cjs');
buildSync({entryPoints:[path.join(root,'app/web/src/dialogs/rainmeterCatalog.ts')],bundle:true,platform:'node',format:'cjs',outfile:output});
const {catalogCategory,groupOriginals,variantKey}=require(output);
const sources=process.argv.slice(2);
assert(sources.length,'Pass original RMSKIN files to test');
for(const [index,source] of sources.entries()) {
  const scratch=path.join(work,'scan-'+index);fs.mkdirSync(scratch);
  const raw=execFileSync(path.join(root,'build/custom/bin/rainmeter_catalog.exe'),[path.resolve(source),scratch],{encoding:'utf8'});
  const skins=raw.trim().split(/\r?\n/).slice(1).filter(Boolean).map((source,index)=>({index,source,name:source,kind:'widget',token:String(index).padStart(16,'0')}));
  const groups=groupOriginals(skins);
  assert.equal(groups.flatMap(g=>g.variants).length,skins.length,'No variants may be discarded');
  assert.equal(new Set(groups.map(g=>g.key)).size,groups.length);
  const suite=path.basename(source).toLowerCase();
  if(suite.includes('refract')) {
    const clock=groups.find(g=>g.nameKey==='large_clock');assert.equal(clock.variants.length,2);
    assert.deepEqual(clock.variants.map(variantKey),['12h','24h']);
    assert.equal(catalogCategory(clock),'clock');
    assert.equal(groups.find(g=>g.nameKey==='cpu_graph').variants.length,2);
    assert.equal(catalogCategory(groups.find(g=>g.nameKey==='cpu_graph')),'system');
    assert(groups.find(g=>g.nameKey==='theme').auxiliary);
  }
  if(suite.includes('bento')) {
    assert.equal(groups.length,3);assert.equal(groups.find(g=>g.nameKey==='dashboard').variants.length,2);
    assert(groups.find(g=>g.nameKey==='settings').auxiliary);
  }
  if(suite.includes('visbubble')) {
    const visualizer=groups.find(g=>g.nameKey==='spectrum');assert.equal(visualizer.variants.length,4);
    assert.equal(catalogCategory(visualizer),'media');
    assert(groups.filter(g=>g!==visualizer).every(g=>g.auxiliary));
  }
  console.log(JSON.stringify({package:path.basename(source),files:skins.length,widgets:groups.filter(g=>!g.auxiliary).length,settings:groups.filter(g=>g.auxiliary).length}));
}
console.log('Original-package grouping, variant preservation and settings separation passed');
