import {useState} from 'react';
import type {RainmeterProperty} from '../types';
import {send} from '../native';
import {t} from '../i18n';

function parseColor(value:string):number[] {
  if (/^[0-9a-f]{6}([0-9a-f]{2})?$/i.test(value)) return [0,2,4,6].map(offset=>offset<value.length?parseInt(value.slice(offset,offset+2),16):255);
  const channels=value.split(',').map(Number);
  return channels.length===3?[...channels,255]:channels;
}
function Gradient({value,label,write}:{value:string;label:string;write:(value:string)=>void}) {
  const parts=value.split('|');
  const stops=parts.map((part,index)=>{const [color,position]=part.split(':');return {channels:parseColor(color),position:position===undefined?(parts.length===1?0:100*index/(parts.length-1)):Number(position)};});
  if(stops.some(stop=>stop.channels.length!==4||stop.channels.some(channel=>!Number.isFinite(channel)))) return <p>{label} · {t('rainmeter.property.custom_color')}</p>;
  const save=(next:typeof stops)=>write(next.length===1?next[0].channels.join(','):next.sort((a,b)=>a.position-b.position).map(stop=>stop.channels.join(',')+':'+stop.position).join('|'));
  return <fieldset><legend>{label}</legend>
    {stops.map((stop,index)=><div key={index}>
      <input aria-label={label} type="color" value={'#'+stop.channels.slice(0,3).map(channel=>channel.toString(16).padStart(2,'0')).join('')}
        onChange={event=>{stop.channels.splice(0,3,...parseColor(event.target.value.slice(1)).slice(0,3));save(stops);}}/>
      <input aria-label={t('rainmeter.property.opacity')} type="number" min={0} max={255} value={stop.channels[3]}
        onChange={event=>{const number=event.target.valueAsNumber;if(Number.isInteger(number)&&number>=0&&number<=255){stop.channels[3]=number;save(stops);}}}/>
      {stops.length>1&&<input aria-label={t('rainmeter.property.stop_position')} type="number" min={0} max={100} value={stop.position}
        onChange={event=>{const number=event.target.valueAsNumber;if(Number.isFinite(number)&&number>=0&&number<=100&&!stops.some((other,i)=>i!==index&&other.position===number)){stop.position=number;save(stops);}}}/>}
      {stops.length>1&&<button type="button" onClick={()=>save(stops.filter((_,i)=>i!==index))}>{t('gradient.remove')}</button>}
    </div>)}
    {stops.length<32&&<button type="button" onClick={()=>{
      const next=[...stops];
      if(next.length===1) next.push({channels:[...next[0].channels],position:100});
      else {let position=50;while(next.some(stop=>stop.position===position)&&position<100)position++;if(position===100)return;next.push({channels:[255,255,255,255],position});}
      save(next);
    }}>{t('rainmeter.property.add_stop')}</button>}
  </fieldset>;
}
function Property({id,property}:{id:string;property:RainmeterProperty}) {
  const [value,setValue]=useState(property.value);
  const write=(next:string)=>{setValue(next);send('setRainmeterProperty',{id,key:property.key,value:next});};
  const label=t(('rainmeter.property.'+property.key.replace(/^(AccentColor|HighlightTextColor|GraphColor|NormalTextColor)[0-7]$/,'$1')) as Parameters<typeof t>[0]);
  if(property.type==='gradient') return <Gradient value={value} label={label} write={write}/>;
  if(property.type==='secret') return <label>{label}<input type="password" autoComplete="off" value={value}
    onChange={event=>setValue(event.target.value)} onBlur={()=>{if(value!==property.value)write(value);}}/></label>;
  if(property.type==='select') return <label>{label}<select value={value} onChange={event=>write(event.target.value)}>
    {property.choices.split('|').map(option=><option key={option} value={option}>{property.key==='Theme'?t(('rainmeter.palette.'+option) as Parameters<typeof t>[0]):option}</option>)}
  </select></label>;
  if(property.type==='color') {
    const channels=value.split(',').map(Number);
    const valid=(channels.length===3||channels.length===4)&&channels.every(channel=>Number.isInteger(channel)&&channel>=0&&channel<=255);
    if(!valid) return <p>{label} · {t('rainmeter.property.custom_color')}</p>;
    const hex='#'+channels.slice(0,3).map(channel=>channel.toString(16).padStart(2,'0')).join('');
    return <label>{label}<input type="color" value={hex} onChange={event=>{
      const next=event.target.value;
      write([parseInt(next.slice(1,3),16),parseInt(next.slice(3,5),16),parseInt(next.slice(5,7),16),channels[3]??255].join(','));
    }}/><input aria-label={label+' '+t('rainmeter.property.opacity')} type="number" min={0} max={255} value={channels[3]??255}
      onChange={event=>{const alpha=event.target.valueAsNumber;if(Number.isInteger(alpha)&&alpha>=0&&alpha<=255)write([...channels.slice(0,3),alpha].join(','));}}/></label>;
  }
  return <label>{label}<input type="number" min={property.min} max={property.max} step={property.step} value={value}
    onChange={event=>setValue(event.target.value)} onBlur={()=>{if(value!==property.value)write(value);}}/></label>;
}
export function RainmeterProperties({id,properties}:{id:string;properties:RainmeterProperty[]}) {
  return properties.length?<div className="props"><p className="inote">{t("rainmeter.property.scope")}</p>
    {properties.some(property=>property.key==='APIKey')&&<p className="inote">{t('rainmeter.property.weather_auth')}</p>}
    {properties.map(property=><Property key={property.key+property.value} id={id} property={property}/>)}</div>:null;
}
