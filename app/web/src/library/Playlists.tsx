import { useState } from 'react';
import { Dialog, DialogSurface, DialogBody, DialogTitle, DialogContent, DialogActions, Input } from '@fluentui/react-components';
import { Add16Regular, ArrowUp16Regular, ArrowDown16Regular, Dismiss16Regular } from '@fluentui/react-icons';
import { t } from '../i18n';
import { send, thumbUrl } from '../native';
import { useStore, openDialog } from '../store';
import type { Playlist } from '../types';
import { Button, Select, IconButton } from '../ui/controls';
import './playlists.css';
const modes = ['lock-order', 'lock-random', 'time', 'daylight', 'week', 'interval'] as const;
export function Playlists() {
  const s = useStore(), settings = s.lib!.settings, themes = s.lib!.themes;
  const [draft, setDraft] = useState<Playlist | null>(null), [theme, setTheme] = useState('');
  const lists = settings.playlists || [];
  const newList = () => setDraft({ id: '', name: t('playlist.untitled'), mode: 'lock-order', minutes: 30, items: [] });
  const update = (patch: Partial<Playlist>) => setDraft(draft && { ...draft, ...patch });
  const item = (at: number, patch: Partial<Playlist['items'][number]>) => update({ items: draft!.items.map((v, n) => n === at ? { ...v, ...patch } : v) });
  const move = (at: number, direction: number) => { const items = [...draft!.items]; [items[at], items[at + direction]] = [items[at + direction], items[at]]; update({ items }); };
  const valid = draft && draft.name.trim() && draft.items.length && Number.isInteger(draft.minutes) && draft.minutes >= 1 && draft.minutes <= 10080;
  return <section className="playlist-section" aria-label={t('playlist.title')}>
    <div className="playlist-head"><strong>{t('playlist.title')}</strong><Button size="sm" icon={<Add16Regular />} onClick={newList}>{t('playlist.new')}</Button></div>
    {!!lists.length && <div className="playlist-grid">{lists.map(p => <article key={p.id} className={'playlist-card' + (settings.activePlaylist === p.id ? ' active' : '')}>
      <div className="playlist-covers">{p.items.slice(0, 3).map((i, n) => { const th = themes.find(th => th.id === i.theme); return th && <img key={n} src={thumbUrl(th.id, th.revision, 240, s.tick)} alt="" />; })}</div>
      <strong className="ellipsis">{p.name}</strong><small>{t(('playlist.mode.' + p.mode) as Parameters<typeof t>[0])} · {p.items.length}</small>
      <div className="playlist-actions"><Button size="sm" onClick={() => send('activatePlaylist', { id: settings.activePlaylist === p.id ? '' : p.id })}>{t(settings.activePlaylist === p.id ? 'playlist.disable' : 'playlist.enable')}</Button><Button size="sm" onClick={() => setDraft(structuredClone(p))}>{t('playlist.edit')}</Button><Button size="sm" onClick={() => openDialog({kind:'confirm',title:t('playlist.delete'),action:t('playlist.delete'),body:[t('playlist.delete.detail')],run:()=>send('removePlaylist',{id:p.id})})}>{t('playlist.delete')}</Button></div>
    </article>)}</div>}
    <Dialog open={!!draft} onOpenChange={(_, data) => { if (!data.open) setDraft(null); }}><DialogSurface className="playlist-dialog"><DialogBody><DialogTitle>{t(draft?.id ? 'playlist.edit' : 'playlist.new')}</DialogTitle><DialogContent>
      {draft && <div className="playlist-form">
        <label>{t('playlist.name')}<Input aria-label={t('playlist.name')} maxLength={64} value={draft.name} onChange={(_, d) => update({ name: d.value })} /></label>
        <label>{t('playlist.rule')}<Select label={t('playlist.rule')} value={draft.mode} onChange={mode => update({ mode })} options={modes.map(value => ({ value, label: t(('playlist.mode.' + value) as Parameters<typeof t>[0]) }))} /></label>
        <p className="t-cap3">{t('playlist.nextlock')}</p>
        {draft.mode === 'interval' && <label>{t('playlist.minutes')}<Input type="number" min={1} max={10080} value={String(draft.minutes)} onChange={(_, d) => update({ minutes: Number(d.value) })} /></label>}
        {(draft.mode === 'time' || draft.mode === 'daylight' || draft.mode === 'week') && <p className="t-cap3">{t('playlist.beijing')}</p>}
        <div className="playlist-add"><Select label={t('playlist.theme')} value={theme || themes[0]?.id || ''} onChange={setTheme} options={themes.map(th => ({ value: th.id, label: th.name }))} /><Button disabled={draft.items.length >= 256 || !themes.length} onClick={() => update({ items: [...draft.items, { theme: theme || themes[0].id, minute: (draft.items.length * 360) % 1440, days: draft.items.length % 2 ? 65 : 62, period: draft.items.length % 4 }] })}>{t('playlist.add')}</Button></div>
        <div className="playlist-items">{draft.items.map((i, n) => <div className="playlist-item" key={n}>
          <span className="ellipsis playlist-item-name">{themes.find(th => th.id === i.theme)?.name || i.theme}</span>
          {draft.mode === 'time' && <Input aria-label={t('playlist.start')} type="time" value={String(Math.floor(i.minute / 60)).padStart(2, '0') + ':' + String(i.minute % 60).padStart(2, '0')} onChange={(_, d) => { const [h, m] = d.value.split(':').map(Number); if (Number.isFinite(h + m)) item(n, {minute:h * 60 + m}); }} />}
          {draft.mode === 'daylight' && <Select label={t('playlist.period')} value={String(i.period)} onChange={v => item(n, {period:+v})} options={[0,1,2,3].map(v=>({value:String(v),label:t(('playlist.period.' + v) as Parameters<typeof t>[0])}))} />}
          {draft.mode === 'week' && <Select label={t('playlist.days')} value={String(i.days)} onChange={v => item(n, {days:+v})} options={[{value:'62',label:t('playlist.weekdays')},{value:'65',label:t('playlist.weekend')},{value:'127',label:t('playlist.everyday')}]} />}
          <IconButton size="sm" label={t('playlist.up')} icon={<ArrowUp16Regular />} disabled={!n} onClick={() => move(n, -1)} />
          <IconButton size="sm" label={t('playlist.down')} icon={<ArrowDown16Regular />} disabled={n === draft.items.length - 1} onClick={() => move(n, 1)} />
          <IconButton size="sm" label={t('playlist.remove')} icon={<Dismiss16Regular />} onClick={() => update({ items: draft.items.filter((_, at) => at !== n) })} />
        </div>)}</div>
        <p className="t-cap3">{t('playlist.fallback')}</p>
      </div>}
    </DialogContent><DialogActions><Button onClick={() => setDraft(null)}>{t('button.cancel')}</Button><Button variant="primary" disabled={!valid || !!s.busy} onClick={() => { send('savePlaylist', {...draft!,name:draft!.name.trim()}); setDraft(null); }}>{t('playlist.save')}</Button></DialogActions></DialogBody></DialogSurface></Dialog>
  </section>;
}
