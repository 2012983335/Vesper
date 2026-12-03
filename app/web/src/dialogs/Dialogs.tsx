// Every dialog the page opens, from the store's list: the newest is on top. Fluent's Dialog keeps
// the focus inside, closes on Esc and animates itself in and out; what is in it is the page's own.
import { useEffect, useMemo, useRef, useState, type ReactNode } from 'react';
import { t as tr, tn } from '../i18n';
import { Dialog, DialogActions, DialogBody, DialogContent, DialogSurface, DialogTitle, useRestoreFocusTarget } from '@fluentui/react-components';
import { Checkmark12Filled, FolderOpen16Regular, Video16Regular } from '@fluentui/react-icons';
import { UacShield } from '../icons';
import { send, thumbUrl, wallpaperUrl } from '../native';
import { edit } from '../preview';
import { DisplaySketch } from '../displays';
import { apply, closeDialog, importFlow, placeOf, screenTheme, themeOf, useStore, workshopFlow, type Dialog as DialogState } from '../store';
import { Button, cx, TextInput } from '../ui/controls';
import { ImportDialog } from './Import';
import { WorkshopDialog } from './Workshop';
import {catalogCategory,groupOriginals,variantKey,type CatalogGroup} from './rainmeterCatalog';
import {RainmeterImage} from './RainmeterImage';
import type {RainmeterOriginal} from '../types';

export function Dialogs() {
  const { dialogs } = useStore();
  return (
    <>
      {dialogs.map(d => <One key={d.id} d={d} />)}
    </>
  );
}

function Frame({ d, title, children, actions, wide }: { d: DialogState; title: string; children: ReactNode; actions?: ReactNode; wide?: boolean }) {
  return (
    <Dialog open onOpenChange={(_, data) => !data.open && closeDialog(d.id)}>
      <DialogSurface className="dialog" style={{ maxWidth: d.kind==='rainmeter'?'960px':wide ? '720px' : '440px' }}>
        <DialogBody>
          <DialogTitle>{title}</DialogTitle>
          <DialogContent>{children}</DialogContent>
          {actions && <DialogActions>{actions}</DialogActions>}
        </DialogBody>
      </DialogSurface>
    </Dialog>
  );
}

function One({ d }: { d: DialogState }) {
  const close = () => closeDialog(d.id);
  switch (d.kind) {
    case 'problem':
      return (
        <Frame d={d} title={tr('dialog.problem.title')} actions={<Button variant="primary" onClick={close}>{tr('button.ok')}</Button>}>
          <p className="selectable dlg-lines">{d.text}</p>
          <p className="t-cap">{tr('ui.error.action')}</p>
        </Frame>
      );
    case 'confirm':
      return (
        <Frame d={d} title={d.title} actions={<>
          <Button autoFocus onClick={close}>{tr('button.cancel')}</Button>
          <Button variant="primary" shield={d.elevated} onClick={() => { close(); d.run(); }}>{d.action}</Button>
        </>}>
          <div className="dlg-text">
            {d.body.map((l, i) => <p key={i} className={i ? 'quiet' : undefined}>{l}</p>)}
          </div>
        </Frame>
      );
    case 'name':
      return <NameDialog d={d} />;
    case 'monitor':
      return <MonitorDialog d={d} />;
    case 'newTheme':
      return <NewThemeDialog d={d} />;
    case 'wallpaper':
      return <WallpaperDialog d={d} />;
    case 'addComponent':
      return <AddComponentDialog d={d} />;
    case 'rainmeter':
      return <RainmeterDialog d={d} />;
    case 'copyComponents':
      return <CopyComponentsDialog d={d} />;
    case 'workshop':
      return <WorkshopDialog d={d} />;
    case 'import':
      return <ImportDialog d={d} />;
  }
}

// A label over its control.
function Labelled({ label, htmlFor, hint, children }: { label: string; htmlFor?: string; hint?: string; children: ReactNode }) {
  return (
    <div className="dlg-field">
      <div className="dlg-label">
        <label htmlFor={htmlFor}>{label}</label>
        {hint && <span className="t-cap3">{hint}</span>}
      </div>
      {children}
    </div>
  );
}

function NameDialog({ d }: { d: Extract<DialogState, { kind: 'name' }> }) {
  const [value, setValue] = useState(d.value);
  const done = () => {
    const v = value.trim();
    if (!v) return;
    closeDialog(d.id);
    d.run(v);
  };
  return (
    <Frame d={d} title={d.title} actions={<>
      <Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>
      <Button variant="primary" shield disabled={!value.trim()} onClick={done}>{d.action}</Button>
    </>}>
      <Labelled label={tr('dialog.name')} htmlFor="dlg-name">
        <TextInput id="dlg-name" value={d.value} maxLength={40} autoFocus live={setValue} onEnter={done} />
      </Labelled>
    </Frame>
  );
}

function MonitorDialog({ d }: { d: Extract<DialogState, { kind: 'monitor' }> }) {
  const s = useStore();
  const t = themeOf(d.theme);
  const pick = (monitor: string) => {
    closeDialog(d.id);
    apply(d.theme, monitor);
  };
  return (
    <Frame d={d} title={tr('dialog.apply.title', { name: t?.name ?? '' })} wide actions={<Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>}>
      <div className="choices">
        {/* Each display named, placed beside the main one and marked in a sketch of the arrangement. */}
        {s.env.monitors.map(m => (
          <button key={m.key} type="button" className="choice" onClick={() => pick(m.key)}>
            <DisplaySketch highlight={m.key} />
            <span className="ellipsis">{m.name}</span>
            <span className="t-cap3 ellipsis">{`${placeOf(m)} · ${m.width}×${m.height}`}</span>
            <span className="t-cap3 ellipsis">{tr('dialog.apply.now', { name: themeOf(screenTheme(m.key))?.name ?? '' })}</span>
          </button>
        ))}
        <button type="button" className="choice" onClick={() => pick('all')}>
          <DisplaySketch highlight="all" />
          <span>{tr('monitor.all')}</span>
          <span className="t-cap3">{tr('dialog.apply.all.detail')}</span>
        </button>
      </div>
    </Frame>
  );
}

// The wallpapers already here, the chosen one outlined and focused first; the last cells bring in
// a new one. The import cell goes straight to a file dialog and the administrator's approval when
// it carries the `shield`, and otherwise first asks what to import; where there is Wallpaper
// Engine and `onWorkshop` is given, a last cell offers its videos. One import runs at a time: while
// one does (the busy bar is up), the cells that bring in a new one are not offered.
function WallpaperGrid({ current, onPick, onImport, importLabel, importDetail, shield, onWorkshop, focusCurrent }: {
  current: string;
  onPick: (id: string) => void;
  onImport: () => void;
  importLabel: string;
  importDetail: string;
  shield?: boolean;
  onWorkshop?: () => void;
  focusCurrent?: boolean;
}) {
  const s = useStore();
  // Closing what the import cell opened over this dialog puts the focus back on that cell.
  const restoreFocus = useRestoreFocusTarget();
  // The dialog puts the focus on its first control as it opens; where the grid is the choice, it
  // goes to the wallpaper chosen now instead, once the dialog has done so.
  const chosen = useRef<HTMLButtonElement>(null);
  useEffect(() => {
    if (!focusCurrent) return;
    const timer = window.setTimeout(() => chosen.current?.focus(), 60);
    return () => clearTimeout(timer);
  }, [focusCurrent]);
  return (
    <div className="pictures" role="listbox" aria-label={tr('inspector.wallpaper')}>
      {s.lib!.wallpapers.map(w => (
        <button key={w.id} ref={current === w.id ? chosen : undefined} type="button" className={cx('pick', current === w.id && 'on')} role="option" aria-selected={current === w.id} onClick={() => onPick(w.id)}>
          <img className="pic" src={wallpaperUrl(w.id)} alt="" draggable={false} />
          <span className="ellipsis">{w.name}</span>
          <span className="t-cap3 ellipsis">{w.meta}</span>
        </button>
      ))}
      <button type="button" className="pick" {...restoreFocus} disabled={!!s.busy} onClick={onImport}>
        <span className="pic browse"><FolderOpen16Regular /></span>
        <span className="ellipsis shielded">{shield && <UacShield />}{importLabel}</span>
        <span className="t-cap3 ellipsis">{importDetail}</span>
      </button>
      {onWorkshop && s.env.wallpaperEngine && (
        <button type="button" className="pick" disabled={!!s.busy} onClick={onWorkshop}>
          <span className="pic browse"><Video16Regular /></span>
          <span className="ellipsis">Wallpaper Engine…</span>
          <span className="t-cap3 ellipsis">{tr('dialog.wallpaper.we.detail')}</span>
        </button>
      )}
    </div>
  );
}

function NewThemeDialog({ d }: { d: Extract<DialogState, { kind: 'newTheme' }> }) {
  const [name, setName] = useState(() => tr('dialog.new.default_name'));
  const [wallpaper, setWallpaper] = useState('default');
  const create = () => {
    closeDialog(d.id);
    send('newTheme', { name: name.trim() || tr('dialog.new.default_name'), wallpaper });
  };
  return (
    <Frame d={d} title={tr('dialog.new.title')} wide actions={<>
      <Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>
      <Button variant="primary" shield onClick={create}>{tr('dialog.new.action')}</Button>
    </>}>
      <div className="dlg-stack">
        <Labelled label={tr('dialog.name')} htmlFor="dlg-new-name">
          <TextInput id="dlg-new-name" value={tr('dialog.new.default_name')} maxLength={40} autoFocus live={setName} />
        </Labelled>
        <Labelled label={tr('inspector.wallpaper')} hint={tr('dialog.new.hint')}>
          {/* This dialog stays under the local file chooser until a kind is chosen. */}
          <WallpaperGrid current={wallpaper} onPick={setWallpaper} importLabel={tr('dialog.new.import')} importDetail={tr('dialog.new.import.detail')}
            onImport={() => importFlow(d.id)} />
        </Labelled>
      </div>
    </Frame>
  );
}

function WallpaperDialog({ d }: { d: Extract<DialogState, { kind: 'wallpaper' }> }) {
  const s = useStore();
  return (
    <Frame d={d} title={tr('dialog.wallpaper.title')} wide actions={<Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>}>
      <WallpaperGrid current={s.open?.wallpaper.ref ?? ''} focusCurrent onPick={ref => { closeDialog(d.id); edit('wallpaper', { ref }); }} importLabel={tr('dialog.import_file')}
        importDetail={tr('dialog.wallpaper.file.detail')} shield onImport={() => { closeDialog(d.id); send('importWallpaper'); }}
        onWorkshop={() => { closeDialog(d.id); workshopFlow(true); }} />
    </Frame>
  );
}

function RainmeterDialog({d}: {d: Extract<DialogState,{kind:'rainmeter'}>}) {
  const state=useStore(),{busy}=state;
  const [selected,setSelected] = useState(d.skins[0]?.index ?? -1);
  const groups=useMemo(()=>groupOriginals(d.originals).filter(group=>!group.auxiliary),[d.originals]);
  const [picked,setPicked]=useState(groups[0]?.variants[0].index??-1);
  const [query,setQuery]=useState(''),[search,setSearch]=useState('');
  const [category,setCategory]=useState(groups.some(g=>!g.auxiliary)?'widgets':'settings'),[page,setPage]=useState(0);
  const [variantChoices,setVariantChoices]=useState<Record<string,number>>({});
  const [diagnostic,setDiagnostic]=useState('');
  const label=(group:CatalogGroup)=>group.nameKey?tr(`rainmeter.name.${group.nameKey}`):
    /[\u3040-\u30ff\u3400-\u9fff]/.test(group.variants[0].name)?group.variants[0].name:tr(`rainmeter.kind.${group.variants[0].kind||'widget'}`);
  const variant=(skin:RainmeterOriginal)=>{
    const key=variantKey(skin);
    if(key) return tr(`rainmeter.variant.${key}`);
    const parts=skin.source.replace(/\\/g,'/').split('/'),stem=parts.at(-1)!.replace(/\.ini$/i,'');
    return stem.toLowerCase()===parts.at(-2)?.toLowerCase()?tr('rainmeter.catalog.default'):stem;
  };
  const filtered=groups.filter(group=>(category==='widgets'?!group.auxiliary:catalogCategory(group)===category)&&
    `${label(group)} ${group.variants.map(skin=>`${skin.name} ${skin.source}`).join(' ')}`.toLowerCase().includes(search));
  const pages=Math.max(1,Math.ceil(filtered.length/3)),currentPage=Math.min(page,pages-1);
  const shown=filtered.slice(currentPage*3,currentPage*3+3);
  const group=groups.find(g=>g.variants.some(skin=>skin.index===picked));
  const skin=group?.variants.find(skin=>skin.index===picked);
  const chosenVariant=(item:CatalogGroup)=>item.variants.find(v=>v.index===(item.key===group?.key?picked:variantChoices[item.key]))||item.variants[0];
  const pickGroup=(item:CatalogGroup)=>setPicked(chosenVariant(item).index);
  const requests=[...new Set([...(skin?[skin.index]:[]),...shown.map(item=>chosenVariant(item).index)])].slice(0,4).join(',');
  useEffect(()=>{
    const refresh=()=>send('rainmeterCatalog',{indices:document.hidden?[]:requests?requests.split(',').map(Number):[]});
    refresh();document.addEventListener('visibilitychange',refresh);
    return()=>document.removeEventListener('visibilitychange',refresh);
  },[requests]);
  useEffect(()=>{const timer=window.setTimeout(()=>setSearch(query.trim().toLowerCase()),200);return()=>clearTimeout(timer);},[query]);
  useEffect(()=>{setPage(0);},[search,category]);
  useEffect(()=>{
    if(!filtered.some(item=>item.variants.some(variant=>variant.index===picked))) setPicked(filtered[0]?chosenVariant(filtered[0]).index:-1);
  },[search,category]);
  useEffect(() => () => send('cancelRainmeter'), []);
  return <Frame d={d} title={tr('rainmeter.choose')} wide actions={<>
    <Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>
    {skin&&d.originals.some(item=>item.layoutActive&&!item.auxiliary)&&<Button disabled={!!busy} onClick={()=>send('saveOriginalRainmeter',{index:d.originals.find(item=>item.layoutActive&&!item.auxiliary)!.index,layout:true})}>{tr('rainmeter.layout.import')}</Button>}
    {skin&&group&&!group.auxiliary&&<Button variant="primary" disabled={!!busy} onClick={()=>send('saveOriginalRainmeter',{
      index:skin.index,name:label(group)+(group.variants.length>1?` · ${variant(skin)}`:''),
    })}>{tr('rainmeter.save')}</Button>}
  </>}>
    <div className="dlg-stack">
      {!!d.layoutWarnings?.length&&<p role="status">{tr("rainmeter.layout.warning")} {d.layoutWarnings.join(", ")}</p>}
      {d.originals.length > 0 && <section className="rm-catalog">
        <div className="rm-toolbar">
          <input type="search" value={query} onChange={event=>setQuery(event.target.value)} aria-label={tr('rainmeter.catalog.search')} placeholder={tr('rainmeter.catalog.search')}/>
          <select value={category} aria-label={tr('rainmeter.catalog.category')} onChange={event=>setCategory(event.target.value)}>
            <option value="widgets">{tr('rainmeter.catalog.widgets')} ({groups.filter(g=>!g.auxiliary).length})</option>
            {(['clock','system','media','other'] as const).map(key=><option key={key} value={key}>
              {tr(`rainmeter.category.${key}`)} ({groups.filter(g=>catalogCategory(g)===key).length})
            </option>)}
          </select>
        </div>
        <p className="t-cap3">{tr('rainmeter.catalog.hint')}</p>
        {d.originals.some(item=>item.auxiliary)&&<p className="t-cap3">{tr("rainmeter.property.settings_access")}</p>}
        <div className="rm-browser">
          <div className="rm-list">
            {shown.map(item=><button type="button" key={item.key} className={cx('rm-item',group?.key===item.key&&'selected')}
              aria-pressed={group?.key===item.key} disabled={!!busy} onClick={()=>pickGroup(item)}>
              <span className="rm-thumb"><RainmeterImage token={chosenVariant(item).token} live/></span>
              <span><strong>{label(item)}</strong><small>{item.variants.length>1?tr('rainmeter.catalog.variants',{count:String(item.variants.length)}):
                item.nameKey?tr(`rainmeter.category.${catalogCategory(item)}`):item.variants[0].name}</small></span>
            </button>)}
            {!shown.length&&<p role="status">{tr('rainmeter.catalog.empty')}</p>}
            <div className="rm-pages">
              <Button size="sm" disabled={!currentPage} onClick={()=>setPage(currentPage-1)}>{tr('rainmeter.catalog.previous')}</Button>
              <span>{currentPage+1} / {pages}</span>
              <Button size="sm" disabled={currentPage>=pages-1} onClick={()=>setPage(currentPage+1)}>{tr('rainmeter.catalog.next')}</Button>
            </div>
          </div>
          {skin&&group&&<div className="rm-detail">
            <h3>{label(group)}</h3>
            {group.auxiliary&&<p className="rm-warning" role="note">{tr('rainmeter.catalog.auxiliary_blocked')}</p>}
            {state.env.hasBattery===false&&(group.nameKey==='battery'||skin.kind==='battery')&&
              <p className="rm-warning" role="note">{tr('rainmeter.catalog.no_battery')}</p>}
            {group.variants.length>1&&<label className="rm-variant">{tr('rainmeter.catalog.variant')}
              <select value={picked} disabled={!!busy} onChange={event=>{
                const index=Number(event.target.value);setVariantChoices(previous=>({...previous,[group.key]:index}));setPicked(index);
              }}>
                {group.variants.map(item=><option key={item.index} value={item.index}>{variant(item)}</option>)}
              </select>
            </label>}
            <div className="rm-stage">
              <RainmeterImage key={skin.token} token={skin.token} live onDiagnostic={setDiagnostic}/>
            </div>
            <p className="t-cap3">{tr('rainmeter.catalog.actual')}</p>
            {skin.information&&<p className="t-cap3">{skin.information}</p>}
            {diagnostic&&<details className="rm-warning"><summary>{tr('rainmeter.catalog.incomplete')}</summary>
              <p>{tr('rainmeter.catalog.incomplete_hint')}</p><p>{diagnostic}</p></details>}
            {group.nameKey==='spectrum'&&<p className="t-cap3">{tr('rainmeter.catalog.audio')}</p>}
            <details className="rm-original"><summary>{tr('rainmeter.catalog.details')}</summary>
              <p>{skin.name}</p><p>{skin.source}</p>
              <Button size="sm" disabled={!!busy} onClick={()=>send('previewRainmeter',{index:skin.index})}>{tr('rainmeter.preview')}</Button>
            </details>
          </div>}
        </div>
      </section>}
        <details><summary>{tr('rainmeter.convert')}</summary><div className="dlg-stack">
      <p>{tr('rainmeter.scope')}</p>
      <div className="choices">{d.skins.map(skin=><button type="button" key={skin.index} className={cx('choice',selected===skin.index&&'selected')} aria-pressed={selected===skin.index} onClick={()=>setSelected(skin.index)}>
        <strong>{skin.name}</strong><span className="t-cap3 ellipsis" title={skin.source}>{skin.source}</span>
        {!!skin.author&&<span className="t-cap3">{skin.author}</span>}
        <span className="t-cap3">{skin.partial?tr('rainmeter.partial',{count:skin.omitted??''}):tr('rainmeter.complete')}</span>
      </button>)}</div>
      {d.skipped>0&&<p className="t-cap3">{tr('rainmeter.skipped',{count:String(d.skipped)})}</p>}
      {d.rejected.length>0&&<details><summary>{tr('rainmeter.details')}</summary><div className="dlg-stack">
        {d.rejected.map(item=><div key={item.source}><strong>{item.source}</strong><p className="t-cap3">{
          item.reason==='runtime'?tr('rainmeter.reason.runtime'):item.reason==='include'?tr('rainmeter.reason.include'):
          item.reason==='limit'?tr('rainmeter.reason.limit'):tr('rainmeter.reason.clock')}</p></div>)}
      </div></details>}
      {!d.skins.length&&!d.rejected.length&&<p>{tr('rainmeter.reason.clock')}</p>}
        <Button variant="primary" shield disabled={selected<0||!!busy} onClick={() => {send('finishRainmeter',{index:selected});closeDialog(d.id);}}>{tr('rainmeter.convert')}</Button>
        </div></details>
    </div>
  </Frame>;
}

function AddComponentDialog({ d }: { d: Extract<DialogState, { kind: 'addComponent' }> }) {
  const s = useStore();
  useEffect(() => () => send('stopRainmeterPreview'), []);
  const add = (component: string) => {
    closeDialog(d.id);
    edit('add', { component });
  };
  return (
    <Frame d={d} title={tr('inspector.add')} wide actions={<Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>}>
      <div className="dlg-stack">
        {s.rainmeterEntries.length > 0 && <section className="dlg-stack">
          <h3>{tr('rainmeter.savedskins')}</h3>
          <div className="choices">{s.rainmeterEntries.map(entry => <div className="choice" key={entry.id}>
            <strong>{entry.name}</strong>
            <label><input type="checkbox" checked={entry.visible} onChange={event=>send('placeSavedRainmeter',{id:entry.id,visible:event.currentTarget.checked})}/>{tr('rainmeter.visible')}</label>
            {(['x','y','size'] as const).map(key=><label key={key}>{tr(key==='x'?'rainmeter.x':key==='y'?'rainmeter.y':'rainmeter.size')} {Math.round(entry[key])}%
              <input type="range" min={key==='size'?1:0} max={100} step={1} value={entry[key]} onChange={event=>send('placeSavedRainmeter',{id:entry.id,[key]:Number(event.currentTarget.value)})}/>
            </label>)}
            <Button onClick={() => send('previewSavedRainmeter',{id:entry.id})}>{tr('rainmeter.preview')}</Button>
            <Button onClick={() => send('removeSavedRainmeter',{id:entry.id})}>{tr('rainmeter.remove')}</Button>
          </div>)}</div>
        </section>}
        <div className="choices">
          {s.lib!.components.map(c => (
            <button key={c.id} type="button" className="choice" onClick={() => add(c.id)}>
              <span className="ellipsis">{c.name}</span>
              <span className="t-cap3 ellipsis">{c.builtIn ? tr('dialog.add.builtin') : c.author ? tr('inspector.by', { author: c.author }) : tr('dialog.add.imported')}</span>
            </button>
          ))}
          <button type="button" className="choice" disabled={!!s.busy} onClick={() => { closeDialog(d.id); send('importRainmeter'); }}>
            <span>{tr('rainmeter.import')}</span><span className="t-cap3">{tr('rainmeter.formats')}</span>
          </button>
          <Button variant="ghost" onClick={() => send('link',{to:'rainmeter'})}>{tr('rainmeter.browse')}</Button>
          {/* A file dialog, then the administrator's approval to install the component. */}
          <button type="button" className="choice" disabled={!!s.busy} onClick={() => { closeDialog(d.id); send('importComponent', { add: true }); }}>
            <span className="shielded"><UacShield />{tr('dialog.import_file')}</span>
            <span className="t-cap3">{tr('dialog.add.xml')}</span>
          </button>
        </div>
        <p className="t-cap3">{tn('dialog.add.room', s.open?.room ?? 0)}</p>
      </div>
    </Frame>
  );
}

// The open theme's components, given to other themes chosen by their pictures, any number at once.
// The components the chosen themes had are replaced; their wallpapers stay.
function CopyComponentsDialog({ d }: { d: Extract<DialogState, { kind: 'copyComponents' }> }) {
  const s = useStore();
  const [chosen, setChosen] = useState<string[]>([]);
  const open = s.open;
  const others = s.lib!.themes.filter(t => t.id !== open?.id);
  // A theme removed while the dialog is open no longer counts.
  const picked = chosen.filter(id => others.some(t => t.id === id));
  const all = others.length > 0 && picked.length === others.length;
  const toggle = (id: string) => setChosen(c => (c.includes(id) ? c.filter(x => x !== id) : [...c, id]));
  const run = () => {
    if (!picked.length) return;
    closeDialog(d.id);
    send('copyComponents', { themes: picked });
  };
  if (!open) return null;
  return (
    <Frame d={d} title={tr('dialog.copy_components.title')} wide actions={<>
      <Button onClick={() => closeDialog(d.id)}>{tr('button.cancel')}</Button>
      <Button variant="primary" disabled={!picked.length} onClick={run}>{tr('dialog.copy_components.action')}</Button>
    </>}>
      <div className="dlg-stack">
        <div className="dlg-text">
          <p>{tr('dialog.copy_components.body', { name: open.name })}</p>
          <p className="quiet">{tr('dialog.copy_components.later', { name: open.name })}</p>
        </div>
        <div className="pictures" role="listbox" aria-multiselectable="true" aria-label={tr('dialog.copy_components.title')}>
          {others.map(t => {
            const on = picked.includes(t.id);
            return (
              <button key={t.id} type="button" className={cx('pick', on && 'on')} role="option" aria-selected={on} onClick={() => toggle(t.id)}>
                <span className="picbox">
                  <img className="pic" src={thumbUrl(t.id, t.revision, 296, s.tick)} alt="" draggable={false} />
                  <span className="tick" aria-hidden="true">{on && <Checkmark12Filled />}</span>
                </span>
                <span className="ellipsis">{t.name}</span>
                <span className="t-cap3 ellipsis">{t.summary}</span>
              </button>
            );
          })}
        </div>
        <div className="dlg-foot">
          <span className="t-cap3">{picked.length ? tn('dialog.copy_components.picked', picked.length) : tr('dialog.copy_components.none')}</span>
          <Button size="sm" onClick={() => setChosen(all ? [] : others.map(t => t.id))}>{tr(all ? 'we.pick_none' : 'we.pick_all')}</Button>
        </div>
      </div>
    </Frame>
  );
}
