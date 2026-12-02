import {useEffect,useState} from 'react';
import {ORIGIN} from '../native';
import {t} from '../i18n';

export function RainmeterImage({token,live=false,onDiagnostic}:{token:string;live?:boolean;onDiagnostic?:(message:string)=>void}) {
  const [url,setUrl]=useState(''),[error,setError]=useState('');
  useEffect(()=>{
    let alive=true,timer=0,previous='',statusAt=0;
    const controller=new AbortController();setUrl('');setError('');
    onDiagnostic?.('');
    const load=async()=>{
      if(document.hidden) {if(alive)timer=window.setTimeout(load,1000);return;}
      try {
        if (onDiagnostic && Date.now()-statusAt>1000) {
          statusAt=Date.now();
          const status=await fetch(`${ORIGIN}rainmeter-catalog/${token}.json`,{cache:'no-store',signal:controller.signal}).then(r=>r.json());
          if (alive&&status.state!=='loading') onDiagnostic(status.diagnostic||'');
        }
        const response=await fetch(`${ORIGIN}rainmeter-catalog/${token}.png`,{cache:'no-store',signal:controller.signal});
        if (!response.ok) throw new Error(t('rainmeter.frame.failed'));
        if (response.headers.get('content-type')?.startsWith('application/json')) {
          const status=await response.json();
          if (alive) setError(status.state==='error'?status.message:'');
        } else {
          const next=URL.createObjectURL(await response.blob());
          try {const image=new Image();image.src=next;await image.decode();}
          catch(failure){URL.revokeObjectURL(next);throw failure;}
          if (!alive) {URL.revokeObjectURL(next);return;}
          setUrl(next);setError('');const old=previous;previous=next;
          if(old) window.setTimeout(()=>URL.revokeObjectURL(old),500);
          if(!live) return;
        }
      } catch(failure) {
        if(alive&&!controller.signal.aborted) setError(failure instanceof Error?failure.message:t('rainmeter.frame.failed'));
      }
      if(alive) timer=window.setTimeout(load,live?250:800);
    };
    timer=window.setTimeout(load,600);
    return()=>{alive=false;clearTimeout(timer);controller.abort();if(previous)URL.revokeObjectURL(previous);};
  },[token,live,onDiagnostic]);
  return url&&!error?<img src={url} alt="" draggable={false}/>:<span className="rm-status" role="status" title={error||undefined}>
    {error?(live?error:t('rainmeter.catalog.unavailable')):t('rainmeter.catalog.loading')}
  </span>;
}
