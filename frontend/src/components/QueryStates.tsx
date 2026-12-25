import { ApiError } from '../api/client'

/** Grey placeholder rows while data loads: the layout does not jump when it arrives */
export function LoadingRows({ rows = 6, label }: { rows?: number; label: string }) {
  return (
    <div role="status" aria-live="polite" className="skeleton-list">
      <span className="visually-hidden">{label}</span>
      {Array.from({ length: rows }, (_, i) => (
        <div key={i} className="skeleton-row" aria-hidden="true" />
      ))}
    </div>
  )
}

/** A failed request: say what happened in plain words, offer to try again */
export function ErrorMessage({ error, onRetry }: { error: unknown; onRetry?: () => void }) {
  const status = error instanceof ApiError ? error.status : undefined
  let text = 'Something went wrong while loading this.'
  if (status === 0) text = 'The server is not reachable right now.'
  else if (status !== undefined && status >= 500)
    text = 'The server had a problem. Please try again in a moment.'
  return (
    <div role="alert" className="message message--error">
      <p>{text}</p>
      {onRetry && (
        <button type="button" className="button" onClick={onRetry}>
          Try again
        </button>
      )}
    </div>
  )
}

export function EmptyMessage({ children }: { children: React.ReactNode }) {
  return <p className="message message--empty">{children}</p>
}
