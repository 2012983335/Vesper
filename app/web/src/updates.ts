import { getState, setState } from './store';
let checking = false;
export function newer(candidate: string, current: string): boolean {
  const parse = (s: string) => /^v?(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?$/.exec(s);
  const a = parse(candidate), b = parse(current); if (!a || !b) return false;
  for (let i = 1; i <= 3; ++i) if (+a[i] !== +b[i]) return +a[i] > +b[i];
  if (!a[4] || !b[4]) return !!b[4] && !a[4];
  const x = a[4].split('.'), y = b[4].split('.');
  for (let i = 0; i < Math.max(x.length, y.length); ++i) {
    if (x[i] === y[i]) continue; if (x[i] === undefined) return false; if (y[i] === undefined) return true;
    const nx = /^\d+$/.test(x[i]), ny = /^\d+$/.test(y[i]);
    if (nx && ny) return +x[i] > +y[i]; if (nx !== ny) return !nx; return x[i] > y[i];
  } return false;
}
export async function checkUpdates(automatic = false) {
  if (checking) return;
  const current = getState().env.version; if (!current) return;
  if (automatic) try {
    const cache = JSON.parse(localStorage.getItem('vesper.update-check') || 'null');
    if (cache && cache.current === current && Date.now() - cache.at < 86400000 && Date.now() >= cache.at) { setState({ update: cache.result }); return; }
  } catch { /* A missing cache only means checking again. */ }
  checking = true; setState({ update: { state: 'checking' } });
  try {
    const response = await fetch('https://api.github.com/repos/2012983335/Vesper/releases?per_page=20', { signal: AbortSignal.timeout(8000), headers: { Accept: 'application/vnd.github+json' } });
    if (!response.ok) throw new Error('Update request failed');
    const data: unknown = await response.json(); if (!Array.isArray(data)) throw new Error('Invalid release list');
    let version = current;
    for (const release of data) {
      if (!release || release.draft || (!current.includes('-') && release.prerelease) || typeof release.tag_name !== 'string' || !Array.isArray(release.assets)) continue;
      if (!release.assets.some((asset: {name?: string}) => /^Vesper-.*-setup\.exe$/.test(asset.name || ''))) continue;
      if (newer(release.tag_name, version)) version = release.tag_name.replace(/^v/, '');
    }
    const result = { state: newer(version, current) ? 'available' as const : 'current' as const, version };
    setState({ update: result }); try { localStorage.setItem('vesper.update-check', JSON.stringify({ current, at: Date.now(), result })); } catch { /* Cache is optional. */ }
  } catch { setState({ update: { state: 'error' } }); }
  finally { checking = false; }
}
