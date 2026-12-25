import { Link, useParams } from 'react-router'
import { isNotFound } from '../../api/client'
import { ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { NotFoundPage } from '../../routes/NotFoundPage'
import { formatKickoff } from '../seasons/format'
import { parseId } from '../seasons/params'
import { ImportStatus } from './ImportStatus'
import { type ImportRunDetails, useImportRun } from './queries'

export function ImportRunPage() {
  const id = parseId(useParams().importId)
  if (id === undefined) return <NotFoundPage what="import" />
  return <ImportRunView id={id} />
}

function ImportRunView({ id }: { id: number }) {
  const { data: run, isPending, isError, error, refetch } = useImportRun(id)

  if (isError && isNotFound(error)) return <NotFoundPage what="import" />
  if (isPending) return <LoadingRows rows={3} label="Loading import" />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />

  return (
    <>
      <p className="breadcrumb">
        <Link to="/admin">Admin</Link> / <Link to="/admin/imports">Imports</Link>
      </p>
      <h1 className="season-title">
        Import #{run.id}: {run.league} {run.season} <ImportStatus status={run.status} />
      </h1>
      <p className="lead">
        Started <time dateTime={run.startedAt}>{formatKickoff(run.startedAt)}</time>
        {run.finishedAt && (
          <>
            , finished <time dateTime={run.finishedAt}>{formatKickoff(run.finishedAt)}</time>
          </>
        )}
        {run.startedBy === null && ' · from the command line'}
      </p>
      {/* aria-live: screen readers hear the change from running to finished */}
      <div aria-live="polite">
        <Outcome run={run} />
      </div>
      <Issues run={run} />
    </>
  )
}

function Outcome({ run }: { run: ImportRunDetails }) {
  if (run.status === 'RUNNING') {
    return (
      <p className="message message--info">Fetching from OpenLigaDB and saving… this page updates itself.</p>
    )
  }
  if (run.status === 'FAILED') {
    return (
      <div role="alert" className="message message--error">
        <p>
          <strong>The import failed. Nothing was saved.</strong>
        </p>
        <p className="error-text">{run.error}</p>
      </div>
    )
  }
  const { created, updated, unchanged, skipped } = run.counts
  return (
    <div className="card">
      <p className="outcome-title">
        {run.dryRun ? 'Dry run finished — nothing was saved.' : 'Import finished.'}
        {!run.dryRun && created + updated === 0 && ' Everything was already up to date.'}
      </p>
      <dl className="counts">
        <div>
          <dt>created</dt>
          <dd>{created}</dd>
        </div>
        <div>
          <dt>updated</dt>
          <dd>{updated}</dd>
        </div>
        <div>
          <dt>unchanged</dt>
          <dd>{unchanged}</dd>
        </div>
        <div>
          <dt>skipped</dt>
          <dd>{skipped}</dd>
        </div>
      </dl>
      {!run.dryRun && <Link to="/">Go to the seasons</Link>}
    </div>
  )
}

function Issues({ run }: { run: ImportRunDetails }) {
  if (run.issues.length === 0) return null
  return (
    <section aria-labelledby="issues-heading">
      <h2 id="issues-heading">Skipped records ({run.counts.skipped})</h2>
      {run.counts.skipped > run.issues.length && (
        <p className="field-help">The first {run.issues.length} are shown.</p>
      )}
      <ul className="issues">
        {run.issues.map((issue, index) => (
          <li key={`${issue.externalId ?? ''}-${index}`}>
            <code>{issue.externalId ?? '—'}</code> {issue.reason}
          </li>
        ))}
      </ul>
    </section>
  )
}
