import type {RainmeterOriginal} from '../types';

// Files in one Rainmeter config folder are mutually exclusive variants, not extra widgets.
const names={
  batteryusage:'battery',battery:'battery',cpuusage:'cpu',cpu:'cpu',cpuvisualizer:'cpu_graph',
  calendar:'calendar',gpuusage:'gpu',gpu:'gpu',largeclock:'large_clock',smallclock:'small_clock',
  clock:'clock',textclock:'text_clock',digitalclock:'digital_clock',analogclock:'analog_clock',date:'date',
  memoryusage:'memory',ram:'memory',myfolders:'folders',netdownload:'download',netupload:'upload',net:'network',
  notes:'notes',processes:'programs',systeminfo:'system',theme:'theme',settings:'settings',settingswindow:'settings',
  colorpopup:'colors',gradientwindow:'gradient',selectpopup:'options',grid:'dashboard',dock:'dock',
  links:'links',weatherinfo:'weather',visualizer:'spectrum',visbubble:'spectrum',translucenttaskbar:'taskbar',disk:'disk',
} as const;
const auxiliary=new Set(['theme','settings','settingswindow','colorpopup','gradientwindow','selectpopup','translucenttaskbar']);
export interface CatalogGroup {key:string;folder:string;nameKey:typeof names[keyof typeof names]|'';auxiliary:boolean;variants:RainmeterOriginal[]}
export function catalogCategory(group:CatalogGroup):'clock'|'system'|'media'|'other'|'settings' {
  if(group.auxiliary) return 'settings';
  if(/clock|calendar|date/.test(group.nameKey)||group.variants[0].kind==='clock') return 'clock';
  if(group.nameKey==='spectrum'||['spectrum','media'].includes(group.variants[0].kind)) return 'media';
  if(['battery','cpu','cpu_graph','gpu','memory','download','upload','network','programs','system','dashboard','weather','disk'].includes(group.nameKey)||
      ['network','memory','system','battery'].includes(group.variants[0].kind)) return 'system';
  return 'other';
}
export function groupOriginals(skins:RainmeterOriginal[]):CatalogGroup[] {
  const groups=new Map<string,CatalogGroup>();
  for(const skin of skins) {
    const parts=skin.source.replace(/\\/g,'/').split('/');parts.pop();
    const folder=parts.at(-1)||skin.name,key=parts.join('/').toLowerCase();
    const normalized=folder.toLowerCase().replace(/[\s_-]/g,'');
    let group=groups.get(key);
    if(!group) {group={key,folder,nameKey:Object.hasOwn(names,normalized)?names[normalized as keyof typeof names]:'',auxiliary:skin.auxiliary??parts.some(p=>auxiliary.has(p.toLowerCase().replace(/[\s_-]/g,''))),variants:[]};groups.set(key,group);}
    group.variants.push(skin);
  }
  return [...groups.values()].sort((a,b)=>Number(a.auxiliary)-Number(b.auxiliary));
}
export function variantKey(skin:RainmeterOriginal) {
  const stem=skin.source.replace(/\\/g,'/').split('/').at(-1)!.replace(/\.ini$/i,'').toLowerCase();
  if (/12h/.test(stem)) return '12h';
  if (/24h/.test(stem)) return '24h';
  if (stem==='large'||stem==='small') return stem;
  if (stem.endsWith('_en')) return 'english';
  if (stem==='choose') return 'choose';
  if (stem==='customize') return 'customize';
  if (stem==='wave') return 'wave';
  if (stem==='wavefilled') return 'wave_filled';
  if (stem==='wavestereo') return 'wave_stereo';
  if (stem==='barextrude') return 'bars';
  return '';
}
