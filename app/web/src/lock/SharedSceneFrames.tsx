import { useEffect, useRef, useState, type CSSProperties } from 'react';
import { SceneFrames } from '../media';
import { listen, listenSharedFrames, releaseFrameBuffer, send } from '../native';

// One read-only pixel buffer and one outstanding request. No image serialization or decoding.
export function SharedSceneFrames({theme,width,height=0,moving,onFrame,style}: {
  theme: string; width: number; height?: number; moving: boolean; onFrame: () => void; style?: CSSProperties;
}) {
  const canvas=useRef<HTMLCanvasElement>(null), callback=useRef(onFrame);
  callback.current=onFrame;
  const [fallback,setFallback]=useState(false);
  useEffect(()=>{
    if(fallback)return;
    const target=canvas.current, context=target?.getContext('2d',{alpha:false});
    if(!target||!context){setFallback(true);return;}
    let token=crypto.randomUUID();
    const started=performance.now();
    let active=true, timer=0, raf=0, buffer:ArrayBuffer|null=null, pixels:ImageData|null=null, pending=false;
    const request=()=>{
      if(!active)return;
      if(document.hidden){timer=window.setTimeout(request,250);return;}
      send('sceneSharedFrame',{token,theme,width,height,motion:moving,time:moving?(performance.now()-started)/1000:0});
    };
    const draw=()=>{
      if(!active||!pending||!pixels)return;
      pending=false;
      context.putImageData(pixels,0,0);
      callback.current();
      if(moving)raf=requestAnimationFrame(request);
    };
    const stopBuffer=listenSharedFrames(e=>{
      const data=e.additionalData;
      if(!active||data?.type!=='sceneShared')return;
      const fresh=e.getBuffer();
      if(data.token!==token){releaseFrameBuffer(fresh);return;}
      if(document.hidden){releaseFrameBuffer(fresh);return;}
      if(buffer)releaseFrameBuffer(buffer);
      buffer=fresh;
      target.width=data.width;target.height=data.height;
      pixels=new ImageData(new Uint8ClampedArray(fresh),data.width,data.height);
      draw();
    });
    const visibility=(visible:boolean)=>{
      clearTimeout(timer);cancelAnimationFrame(raf);pending=false;pixels=null;
      if(buffer){releaseFrameBuffer(buffer);buffer=null;}
      send('sceneSharedStop',{token});
      // A reply can be lost while WebView is suspended. Ignore it and start a new handshake.
      token=crypto.randomUUID();
      if(visible)request();
    };
    const stopMessages=listen(message=>{
      if(message.type==='previewVisibility'){visibility(message.visible);return;}
      if(message.type!=='sceneSharedFrame'||message.token!==token||!active||document.hidden)return;
      if(!message.available){setFallback(true);return;}
      if(message.ready){pending=true;draw();}
      else timer=window.setTimeout(request,30);
    });
    const documentVisibility=()=>visibility(!document.hidden);
    document.addEventListener('visibilitychange',documentVisibility);
    // A resize can replace this consumer several times; launch only after it settles.
    timer=window.setTimeout(request,150);
    return ()=>{
      active=false;clearTimeout(timer);cancelAnimationFrame(raf);stopBuffer();stopMessages();
      document.removeEventListener('visibilitychange',documentVisibility);
      if(buffer)releaseFrameBuffer(buffer);
      send('sceneSharedStop',{token});
    };
  },[theme,width,height,moving,fallback]);
  if(fallback)return <SceneFrames theme={theme} width={width} height={height} moving={moving} onFrame={onFrame} style={style}/>;
  return <canvas ref={canvas} className="shared-scene" aria-hidden="true" style={{position:'absolute',inset:0,width:'100%',height:'100%',pointerEvents:'none',...style}}/>;
}
