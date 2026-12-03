import { getState, setState } from './store';
import { listen, send } from './native';
let checking = false;

listen(message => {
  if (message.type !== 'update') return;
  setState({ update: message });
  if (['checking', 'downloading', 'verifying', 'installing'].includes(message.state)) return;
  checking = false;
  if (message.state === 'available' || message.state === 'current') {
    try {
      localStorage.setItem('vesper.update-check', JSON.stringify({
        current: getState().env.version, at: Date.now(), result: message,
      }));
    } catch { /* Cache is optional. */ }
  }
});

export async function checkUpdates(automatic = false) {
  if (checking) return;
  const current = getState().env.version;
  if (!current) return;
  if (automatic) {
    try {
      const cache = JSON.parse(localStorage.getItem('vesper.update-check') || 'null');
      if (cache?.current === current && Date.now() - cache.at < 86400000 && Date.now() >= cache.at) {
        setState({ update: cache.result });
        return;
      }
    } catch { /* A missing cache only means checking again. */ }
  }
  checking = true;
  setState({ update: { state: 'checking' } });
  send('checkUpdates', { install: !automatic });
}
