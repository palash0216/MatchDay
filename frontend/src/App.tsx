import { HealthStatus } from './features/health/HealthStatus'

export default function App() {
  return (
    <>
      <header className="site-header">
        <span className="logo" aria-hidden="true">
          ⚽
        </span>
        <span className="brand">Matchday</span>
      </header>
      <main className="page">
        <h1>Matchday</h1>
        <p className="lead">League tables, fixtures, top scorers and season forecasts.</p>
        <section className="card" aria-labelledby="server-heading">
          <h2 id="server-heading">Server</h2>
          <HealthStatus />
        </section>
      </main>
    </>
  )
}
