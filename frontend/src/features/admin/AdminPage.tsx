import { useAuth } from '../auth/useAuth'

export function AdminPage() {
  const { user } = useAuth()
  return (
    <>
      <h1>Admin</h1>
      <p className="lead">Logged in as {user?.displayName}.</p>
      <div className="card">
        <h2>Coming next</h2>
        <ul>
          <li>Import seasons from OpenLigaDB and watch them finish</li>
          <li>Run season forecasts</li>
        </ul>
      </div>
    </>
  )
}
