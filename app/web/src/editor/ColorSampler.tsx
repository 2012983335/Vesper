import { useEffect, useRef, useState } from 'react';
import { createPortal } from 'react-dom';
import { t } from '../i18n';
import { lockUrl } from '../native';
import { getState, toast } from '../store';
import { Button } from '../ui/controls';

// Freeze the wallpaper frame in the editor, without widgets, selection handles or screen capture.
export function ColorSampler({ onPick, onCancel }: { onPick: (color: string) => void; onCancel: () => void }) {
  const [sample, setSample] = useState<{ canvas: HTMLCanvasElement; image: string; rect: DOMRect } | null>(null);
  const [point, setPoint] = useState({ x: 0, y: 0 });
  const area = useRef<HTMLButtonElement>(null);
  useEffect(() => {
    let active = true;
    const capture = async () => {
      const stage = document.querySelector<HTMLElement>('[data-stage]'), theme = getState().open;
      if (!stage || !theme) throw new Error('No wallpaper preview');
      const rect = stage.getBoundingClientRect(), canvas = document.createElement('canvas');
      canvas.width = Math.max(1, Math.round(rect.width * devicePixelRatio));
      canvas.height = Math.max(1, Math.round(rect.height * devicePixelRatio));
      const ctx = canvas.getContext('2d', { willReadFrequently: true })!;
      ctx.fillStyle = '#000'; ctx.fillRect(0, 0, canvas.width, canvas.height);
      const video = stage.querySelector<HTMLVideoElement>('.view > video');
      const frame = stage.querySelector<HTMLImageElement>('.view > img:not(.layer)');
      const still = async () => {
        const image = new Image();
        image.src = lockUrl(theme.id, 'still', `w=${canvas.width}&h=${canvas.height}`);
        await image.decode();
        return image;
      };
      let source: HTMLImageElement | HTMLVideoElement;
      if (video && video.readyState >= 2) source = video;
      else if (frame?.complete && frame.naturalWidth) source = frame;
      else source = await still();
      if (source instanceof HTMLVideoElement) {
        const fit = getComputedStyle(source).objectFit;
        const scale = (fit === 'contain' ? Math.min : Math.max)(canvas.width / source.videoWidth, canvas.height / source.videoHeight);
        const w = fit === 'fill' ? canvas.width : source.videoWidth * scale;
        const h = fit === 'fill' ? canvas.height : source.videoHeight * scale;
        ctx.filter = theme.brightness < 1 ? `brightness(${theme.brightness})` : 'none';
        ctx.drawImage(source, (canvas.width - w) / 2, (canvas.height - h) / 2, w, h);
      } else ctx.drawImage(source, 0, 0, canvas.width, canvas.height);
      // Reading a pixel here also checks that the source is available for sampling.
      try { ctx.getImageData(0, 0, 1, 1); }
      catch (error) {
        if (!(error instanceof DOMException) || error.name !== 'SecurityError') throw error;
        const image = await still();
        canvas.width = canvas.width; // Clear a cross-origin video's canvas before using the local still.
        ctx.drawImage(image, 0, 0, canvas.width, canvas.height);
      }
      if (active) { setPoint({ x: Math.floor(canvas.width / 2), y: Math.floor(canvas.height / 2) }); setSample({ canvas, image: canvas.toDataURL(), rect }); }
    };
    capture().catch(() => { if (active) { toast(t('color.sample.failed')); onCancel(); } });
    const escape = (event: KeyboardEvent) => { if (event.key === 'Escape') { event.preventDefault(); event.stopPropagation(); onCancel(); } };
    window.addEventListener('keydown', escape, true);
    return () => { active = false; window.removeEventListener('keydown', escape, true); };
  }, []);
  useEffect(() => { if (sample) area.current?.focus(); }, [sample]);
  if (!sample) return null;
  const { canvas, rect, image } = sample;
  const colorAt = (x: number, y: number) => {
    const rgb = canvas.getContext('2d')!.getImageData(x, y, 1, 1).data;
    return '#' + [...rgb.slice(0, 3)].map(value => value.toString(16).padStart(2, '0')).join('').toUpperCase();
  };
  const at = (x: number, y: number) => ({ x: Math.min(canvas.width - 1, Math.max(0, Math.floor((x - rect.left) / rect.width * canvas.width))), y: Math.min(canvas.height - 1, Math.max(0, Math.floor((y - rect.top) / rect.height * canvas.height))) });
  const color = colorAt(point.x, point.y);
  const px = point.x / canvas.width * rect.width, py = point.y / canvas.height * rect.height;
  return createPortal(<div className="sample-cover" role="dialog" aria-modal="true" aria-label={t('color.sample')} onClick={onCancel}>
    <button ref={area} type="button" className="sample-area" aria-label={t('color.sample.keyboard')}
      style={{ left: rect.left, top: rect.top, width: rect.width, height: rect.height }}
      onPointerMove={event => setPoint(at(event.clientX, event.clientY))}
      onClick={event => { event.stopPropagation(); const p = event.detail ? at(event.clientX, event.clientY) : point; onPick(colorAt(p.x, p.y)); }}
      onKeyDown={event => {
        if (!event.key.startsWith('Arrow')) return;
        event.preventDefault();
        setPoint({ x: Math.min(canvas.width - 1, Math.max(0, point.x + (event.key === 'ArrowRight' ? 1 : event.key === 'ArrowLeft' ? -1 : 0))), y: Math.min(canvas.height - 1, Math.max(0, point.y + (event.key === 'ArrowDown' ? 1 : event.key === 'ArrowUp' ? -1 : 0))) });
      }}>
      <img src={image} alt="" draggable={false} />
      <span className="sample-lens" style={{ left: Math.min(Math.max(0, px + 18), Math.max(0, rect.width - 116)), top: Math.min(Math.max(0, py + 18), Math.max(0, rect.height - 132)) }}>
        <i style={{ backgroundImage: `url(${image})`, backgroundSize: `${canvas.width * 8}px ${canvas.height * 8}px`, backgroundPosition: `${48 - point.x * 8}px ${48 - point.y * 8}px` }} />
        <span style={{ borderTopColor: color }}>{color}</span>
      </span>
    </button>
    <div className="sample-help" onClick={event => event.stopPropagation()}><span>{t('color.sample.tip')}</span><Button size="sm" onClick={onCancel}>{t('button.cancel')}</Button></div>
  </div>, document.body);
}
