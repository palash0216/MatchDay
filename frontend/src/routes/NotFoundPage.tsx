import { Link } from 'react-router'

export function NotFoundPage({ what = 'page' }: { what?: string }) {
  return (
    <div className="message message--empty">
      <h1>Not found</h1>
      <p>This {what} does not exist (anymore).</p>
      <Link to="/">Back to all seasons</Link>
    </div>
  )
}
