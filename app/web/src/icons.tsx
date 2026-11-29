import { t } from './i18n';

// The one icon Fluent's set does not have: Windows' shield for "this asks for administrator approval".
export function UacShield({ className }: { className?: string }) {
  return (
    <svg viewBox="0 0 16 16" width="14" height="14" role="img" aria-label={t('ui.permission.admin')} className={className} style={{ flex: 'none' }}>
      <title>{t('ui.permission.admin')}</title>
      <path d="M8 1 2.5 3.2v4.3C2.5 11 4.8 13.6 8 15c3.2-1.4 5.5-4 5.5-7.5V3.2z" fill="#4c8dff" />
      <path d="M8 1v7H2.5v-.5V3.2zM8 8h5.5c0 3.5-2.3 6.1-5.5 7.5z" fill="#f5c542" />
    </svg>
  );
}
