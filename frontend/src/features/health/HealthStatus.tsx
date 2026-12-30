import { useQuery } from '@tanstack/react-query'
import { api, ApiError } from '../../api/client'
import type { components } from '../../api/schema'

type Readiness = components['schemas']['Readiness']

// A 503 is still an answer: the server is up but not ready, and its body says why
// (database down, schema behind, shutting down). Only "no answer at all" is an error.
async function fetchReadiness(): Promise<Readiness> {
  const result = await api.GET('/health/ready').catch(() => {
    throw new ApiError(0) // no HTTP answer at all
  })
  const body = result.data ?? result.error
  if (body && typeof body.status === 'string') return body
  throw new ApiError(result.response.status)
}

function notReadyText(data: Readiness): string {
  return data.reason ?? `database ${data.database ?? 'unknown'}` // older servers: no reason
}

/** Shows whether the backend (through the proxy) is up and ready, and if not, why. */
export function HealthStatus({ compact = false }: { compact?: boolean }) {
  const { data, isPending, isError } = useQuery({
    queryKey: ['health', 'ready'],
    queryFn: fetchReadiness,
    refetchInterval: 10_000,
  })

  if (isPending) {
    return <p role="status">{compact ? '…' : 'Checking the server…'}</p>
  }
  if (isError) {
    return (
      <p role="status" className="status status--down">
        {compact ? 'API offline' : 'API not reachable. Is the backend running on port 8080?'}
      </p>
    )
  }
  if (data.status === 'ok') {
    return (
      <p role="status" className="status status--up">
        {compact ? `API ${data.version}` : `API ${data.version} · database up`}
      </p>
    )
  }
  const why = notReadyText(data)
  return (
    <p role="status" className="status status--warn" title={why}>
      {compact ? 'API not ready' : `API ${data.version} · ${why}`}
    </p>
  )
}
