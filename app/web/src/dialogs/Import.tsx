// Local file kinds; Wallpaper Engine's library has its own entry in the Import menu.
// File types come from the native file dialog (environment `importable`).
import { useId, type ReactNode } from 'react';
import { Dialog, DialogActions, DialogBody, DialogContent, DialogSurface, DialogTitle } from '@fluentui/react-components';
import { Box20Regular, Image20Regular, Video20Regular, VideoClipMultiple20Regular } from '@fluentui/react-icons';
import { list, t as tr } from '../i18n';
import { UacShield } from '../icons';
import { closeDialog, importKind, useStore, type Dialog as DialogState } from '../store';
import type { ImportKind } from '../types';
import { Button, cx } from '../ui/controls';

const ICONS: Record<ImportKind, ReactNode> = { media: <Image20Regular />, project: <Box20Regular />, video: <Video20Regular />, picture: <Image20Regular />, package: <Box20Regular />, web: <VideoClipMultiple20Regular />, scene: <Box20Regular /> };
const KINDS: ImportKind[] = ['media', 'project'];

export function ImportDialog({ d }: { d: Extract<DialogState, { kind: 'import' }> }) {
  const s = useStore();
  const close = () => closeDialog(d.id);
  const choose = (kind: ImportKind) => {
    close();
    importKind(kind, d.from);
  };
  const busy = !!s.busy;
  return (
    <Dialog open onOpenChange={(_, data) => !data.open && close()}>
      <DialogSurface className="dialog" style={{ maxWidth: '480px' }}>
        <DialogBody>
          <DialogTitle>{tr('dialog.import.title')}</DialogTitle>
          <DialogContent>
            <div className="kinds">
              {KINDS.map(k => (
                // A file dialog follows, then the administrator's approval to install what is chosen.
                <Kind key={k} icon={ICONS[k]} name={tr(`dialog.import.${k}`)} shield detail={tr(`dialog.import.${k}.detail`)}
                  types={list(s.env.importable[k].map(e => '.' + e))} unavailable={busy} onChoose={() => choose(k)} />
              ))}
            </div>
          </DialogContent>
          <DialogActions>
            <Button onClick={close}>{tr('button.cancel')}</Button>
          </DialogActions>
        </DialogBody>
      </DialogSurface>
    </Dialog>
  );
}

// One kind: a button named by its name and described by what it makes and the types it takes.
// An unavailable one can still be reached by the keyboard, so its reason is read out, but does nothing.
function Kind({ icon, name, shield, detail, types, unavailable, onChoose }: {
  icon: ReactNode;
  name: string;
  shield?: boolean;
  detail: string;
  types: string;
  unavailable?: boolean;
  onChoose: () => void;
}) {
  const id = useId();
  return (
    <button type="button" className={cx('kind', unavailable && 'off')} aria-labelledby={id + 'n'} aria-describedby={`${id}d ${id}t`}
      aria-disabled={unavailable || undefined} onClick={() => !unavailable && onChoose()}>
      <span className="kind-icon" aria-hidden="true">{icon}</span>
      <span className="kind-text">
        <span className="kind-name" id={id + 'n'}>{shield && <UacShield />}{name}</span>
        <span className="t-cap" id={id + 'd'}>{detail}</span>
        <span className="t-cap3 kind-types" id={id + 't'} title={types}>{types}</span>
      </span>
    </button>
  );
}
