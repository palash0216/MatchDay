import { type FormEvent, useState } from 'react'
import { Link, useNavigate } from 'react-router'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { formatKickoff } from '../seasons/format'
import { type ImportFormErrors, validateImportForm } from './importRules'
import { ImportStatus } from './ImportStatus'
import { type ImportRequest, startImportErrorMessage, useImportHistory, useStartImport } from './queries'

export function ImportsPage() {
  return (
    <>
      <p className="breadcrumb">
        <Link to="/admin">Admin</Link>
      </p>
      <h1>Import from OpenLigaDB</h1>
      <ImportForm />
      <h2>History</h2>
      <ImportHistory />
    </>
  )
}

function ImportForm() {
  const start = useStartImport()
  const navigate = useNavigate()
  const [errors, setErrors] = useState<ImportFormErrors>({})
  const [submitted, setSubmitted] = useState<ImportRequest>()

  const onSubmit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault()
    const data = new FormData(event.currentTarget)
    const form = {
      league: String(data.get('league') ?? '').trim(),
      season: String(data.get('season') ?? '').trim(),
      dryRun: data.get('dryRun') === 'on',
    }
    const found = validateImportForm(form)
    setErrors(found)
    if (found.league || found.season) return // nothing sent: the API would refuse it too

    const request: ImportRequest = { league: form.league, season: Number(form.season), dryRun: form.dryRun }
    setSubmitted(request)
    start.mutate(request, {
      // 202 Accepted: the job is queued; its page shows how it goes
      onSuccess: (run) => void navigate(`/admin/imports/${run.id}`),
    })
  }

  return (
    <form className="form card import-form" onSubmit={onSubmit} noValidate>
      <div className="form-row">
        {/* The help text is NOT inside the <label>: it would become part of the field's
            name ("League bl1 = 1. Bundesliga …"). It is linked with aria-describedby. */}
        <div className="field">
          <label htmlFor="import-league">League</label>
          <input
            id="import-league"
            name="league"
            defaultValue="bl1"
            autoCapitalize="none"
            spellCheck={false}
            aria-invalid={errors.league ? true : undefined}
            aria-describedby="league-help"
          />
          <small id="league-help" className={errors.league ? 'field-error' : 'field-help'}>
            {errors.league ?? 'bl1 = 1. Bundesliga, bl2 = 2. Bundesliga'}
          </small>
        </div>
        <div className="field">
          <label htmlFor="import-season">Season</label>
          <input
            id="import-season"
            name="season"
            defaultValue="2024"
            inputMode="numeric"
            aria-invalid={errors.season ? true : undefined}
            aria-describedby="season-help"
          />
          <small id="season-help" className={errors.season ? 'field-error' : 'field-help'}>
            {errors.season ?? 'The year it starts: 2024 = 2024/25'}
          </small>
        </div>
      </div>
      <label className="checkbox">
        <input type="checkbox" name="dryRun" /> Dry run — check and count everything, save nothing
      </label>
      {start.isError && (
        <p role="alert" className="message message--error">
          {startImportErrorMessage(start.error, submitted)}
        </p>
      )}
      <button type="submit" className="button button--primary" disabled={start.isPending}>
        {start.isPending ? 'Starting…' : 'Start import'}
      </button>
    </form>
  )
}

function ImportHistory() {
  const { data, isPending, isError, error, refetch } = useImportHistory()
  if (isPending) return <LoadingRows rows={4} label="Loading import history" />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />
  if (data.length === 0) return <EmptyMessage>No imports yet.</EmptyMessage>

  return (
    <div className="table-scroll">
      <table className="table">
        <caption className="visually-hidden">Recent imports, newest first</caption>
        <thead>
          <tr>
            <th scope="col" className="num">
              #
            </th>
            <th scope="col">Import</th>
            <th scope="col">Status</th>
            <th scope="col" className="wide">
              Started
            </th>
            <th scope="col">Result</th>
          </tr>
        </thead>
        <tbody>
          {data.map((run) => (
            <tr key={run.id}>
              <td className="num">
                <Link to={`/admin/imports/${run.id}`}>{run.id}</Link>
              </td>
              <th scope="row">
                {run.league} {run.season}
                {run.dryRun && <span className="tag">dry run</span>}
              </th>
              <td>
                <ImportStatus status={run.status} />
              </td>
              <td className="wide">
                <time dateTime={run.startedAt}>{formatKickoff(run.startedAt)}</time>
              </td>
              <td>{run.status === 'FAILED' ? 'see details' : summary(run.counts)}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  )
}

function summary(counts: { created: number; updated: number; unchanged: number; skipped: number }): string {
  const parts = [
    counts.created > 0 && `${counts.created} created`,
    counts.updated > 0 && `${counts.updated} updated`,
    counts.unchanged > 0 && `${counts.unchanged} unchanged`,
    counts.skipped > 0 && `${counts.skipped} skipped`,
  ].filter(Boolean)
  return parts.length > 0 ? parts.join(' · ') : '—'
}
