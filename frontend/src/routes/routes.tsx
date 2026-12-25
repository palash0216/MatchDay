import type { RouteObject } from 'react-router'
import { AdminPage } from '../features/admin/AdminPage'
import { LoginPage } from '../features/auth/LoginPage'
import { RequireAdmin } from '../features/auth/RequireAdmin'
import { MatchesTab } from '../features/seasons/MatchesTab'
import { SeasonListPage } from '../features/seasons/SeasonListPage'
import { SeasonPage } from '../features/seasons/SeasonPage'
import { StandingsTab } from '../features/seasons/StandingsTab'
import { TopScorersTab } from '../features/seasons/TopScorersTab'
import { Layout } from './Layout'
import { NotFoundPage } from './NotFoundPage'

// One route table for the app AND the tests (createMemoryRouter(routes, ...))
export const routes: RouteObject[] = [
  {
    element: <Layout />,
    children: [
      { index: true, element: <SeasonListPage /> },
      {
        path: 'seasons/:seasonId',
        element: <SeasonPage />,
        children: [
          { index: true, element: <StandingsTab /> },
          { path: 'matches', element: <MatchesTab /> },
          { path: 'scorers', element: <TopScorersTab /> },
        ],
      },
      { path: 'login', element: <LoginPage /> },
      {
        path: 'admin',
        element: <RequireAdmin />,
        children: [{ index: true, element: <AdminPage /> }],
      },
      { path: '*', element: <NotFoundPage /> },
    ],
  },
]
