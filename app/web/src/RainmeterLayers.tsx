import {useEffect, useRef, useState} from 'react';
import {ORIGIN} from './native';
import {t} from './i18n';
import {useStore} from './store';

function Layer({entry}:{entry:{id:string;name:string;x:number;y:number;size:number;layoutX?:number;layoutY?:number;canvasWidth?:number;canvasHeight?:number}}) {
  const [url,setUrl]=useState('');
  const [dimensions,setDimensions]=useState({width:0,height:0});
  const [error,setError]=useState('');
  const [diagnostic,setDiagnostic]=useState('');
  const current=useRef('');
  useEffect(()=>()=>{if(url)URL.revokeObjectURL(url);},[url]);
  useEffect(()=>{
    let alive=true,timer=0,statusAt=0;
    const controller=new AbortController();
    const load=async()=>{
      try {
        if (document.visibilityState==='hidden') return;
        if (Date.now()-statusAt>=1000) {
          statusAt=Date.now();
          const status=await fetch(`${ORIGIN}rainmeter-frame/${entry.id}.json`,{cache:'no-store',signal:controller.signal}).then(r=>r.json());
          if (alive && status.state!=='loading') setDiagnostic(status.diagnostic||'');
        }
        const response=await fetch(`${ORIGIN}rainmeter-frame/${entry.id}.png`,{cache:'no-store',signal:controller.signal});
        if (!response.ok) throw new Error(t('rainmeter.frame.failed'));
        if (response.headers.get('content-type')?.startsWith('application/json')) {
          const status=await response.json();
          if (alive && status.state==='error') setError(status.message||t('rainmeter.frame.failed'));
          return;
        }
        const next=URL.createObjectURL(await response.blob());
        try {
          const image=new Image();image.src=next;await image.decode();
          if (!alive) {URL.revokeObjectURL(next);return;}
          setDimensions({width:image.naturalWidth,height:image.naturalHeight});
          current.current=next;setUrl(next);setError('');
        } catch (failure) {URL.revokeObjectURL(next);throw failure;}
      } catch (failure) {
        if (alive && !controller.signal.aborted) setError(failure instanceof Error?failure.message:t('rainmeter.frame.failed'));
      } finally {if (alive) timer=window.setTimeout(load,100);}
    };
    void load();
    return()=>{alive=false;clearTimeout(timer);controller.abort();if(current.current)URL.revokeObjectURL(current.current);current.current='';};
  },[entry.id]);
  const layout=!!entry.canvasWidth&&!!entry.canvasHeight;
  const x=layout?100*((entry.layoutX||0)+dimensions.width/2)/entry.canvasWidth!:entry.x;
  const y=layout?100*((entry.layoutY||0)+dimensions.height/2)/entry.canvasHeight!:entry.y;
  const size=layout?100*dimensions.height/entry.canvasHeight!:entry.size;
  const position={position:'absolute' as const,left:`${x}%`,top:`${y}%`,transform:'translate(-50%,-50%)'};
  return <>
    {url&&!error&&<img src={url} alt={entry.name} draggable={false} style={{...position,height:`${size}%`,width:'auto',maxWidth:'none'}}/>}
    {url&&!error&&diagnostic&&<span role="status" style={{...position,color:'white',background:'#222d',padding:'4px 8px',fontSize:12}}>{diagnostic}</span>}
    {(!url||error)&&<span role="status" style={{...position,color:'white',background:'#222d',padding:'8px 12px',borderRadius:6,fontSize:14}}>{error||t('rainmeter.frame.loading')}</span>}
  </>;
}
export function RainmeterLayers({theme}:{theme:string}) {
  const s=useStore();
  if(s.rainmeterTheme!==theme||!s.lib?.settings.components)return null;
  return <div style={{position:'absolute',inset:0,overflow:'hidden',pointerEvents:'none'}}>
    {s.rainmeterEntries.filter(entry=>entry.visible).map(entry=><Layer key={entry.id} entry={entry}/>)}
  </div>;
}
