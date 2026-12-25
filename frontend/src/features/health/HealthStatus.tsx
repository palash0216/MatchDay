import { useQuery } from '@tanstack/react-query'
import { api, ApiError, unwrap } from '../../api/client'
import type { components } from '../../api/schema'

type Readiness = components['schemas']['Readiness']

// 503 still means "the server answered": it is up, but its database is not
async function fetchReadiness(): Promise<Readiness> {
  try {
    return await unwrap(api.GET('/health/ready'))
  } catch (error) {
    if (error instanceof ApiError && error.status === 503) {
      return { status: 'unavailable', database: 'down', version: 'unknown' }
    }
    throw error
  }
}

/** Shows whether the backend (through the dev proxy) and its database are up. */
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
  const databaseUp = data.database === 'up'
  return (
    <p role="status" className={`status ${databaseUp ? 'status--up' : 'status--warn'}`}>
      {compact && databaseUp
        ? `API ${data.version}`
        : `API ${data.version} · database ${databaseUp ? 'up' : 'down'}`}
    </p>
  )
}
