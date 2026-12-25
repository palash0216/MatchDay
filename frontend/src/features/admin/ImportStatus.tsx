import type { ImportRun } from './queries'

const LABEL: Record<ImportRun['status'], string> = {
  RUNNING: 'running',
  SUCCEEDED: 'succeeded',
  FAILED: 'failed',
}

export function ImportStatus({ status }: { status: ImportRun['status'] }) {
  return (
    <span className={`badge badge--import-${status.toLowerCase()}`}>
      {status === 'RUNNING' && <span className="spinner" aria-hidden="true" />}
      {LABEL[status]}
    </span>
  )
}
