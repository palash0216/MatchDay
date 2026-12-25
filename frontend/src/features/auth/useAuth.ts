import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { useCallback, useSyncExternalStore } from 'react'
import { api, ApiError, unwrap } from '../../api/client'
import type { components } from '../../api/schema'
import { session, validToken } from '../../api/session'

export type UserProfile = components['schemas']['UserProfile']
export type AuthStatus = 'anonymous' | 'loading' | 'authenticated' | 'error'

export interface Credentials {
  email: string
  password: string
}

export function useSession() {
  return useSyncExternalStore(session.subscribe, session.snapshot)
}

/**
 * Who is logged in. The token says "someone logged in"; GET /me says WHO and with
 * which roles. Roles are always taken from the server, never decoded from the token
 * in the browser: the token's content is not verified here, the server's answer is.
 */
export function useAuth() {
  const state = useSession()
  const token = validToken(state)
  const queryClient = useQueryClient()

  const me = useQuery({
    queryKey: ['me', token],
    queryFn: () => unwrap(api.GET('/me')),
    enabled: token !== null,
    staleTime: Infinity, // roles change rarely; a 401 on any request ends the session anyway
    retry: false,
  })

  // Stable function: Layout uses it in an effect's dependency list
  const logout = useCallback(() => {
    session.clear('logout')
    queryClient.removeQueries({ queryKey: ['me'] })
  }, [queryClient])

  let status: AuthStatus = 'anonymous'
  if (token !== null) {
    if (me.isPending) status = 'loading'
    else if (me.isError)
      status = me.error instanceof ApiError && me.error.status === 401 ? 'anonymous' : 'error'
    else status = 'authenticated'
  }
  const user = status === 'authenticated' ? me.data : undefined

  return {
    status,
    user,
    isAdmin: user?.roles.includes('ADMIN') ?? false,
    sessionExpired: state.expiredNotice || (state.token !== null && token === null),
    retry: () => void me.refetch(),
    logout,
  }
}

export function useLogin() {
  return useMutation({
    mutationFn: (credentials: Credentials) => unwrap(api.POST('/auth/login', { body: credentials })),
    onSuccess: (response) => session.save(response.accessToken, response.expiresIn),
  })
}

/** What to tell the user about a failed login. Never echoes the password. */
export function loginErrorMessage(error: unknown): string {
  if (!(error instanceof ApiError)) return 'Login failed. Please try again.'
  switch (error.status) {
    case 401:
      return 'Email or password is wrong.'
    case 429: {
      const seconds = error.retryAfter ?? 60
      return `Too many login attempts. Please wait ${seconds} second${seconds === 1 ? '' : 's'} and try again.`
    }
    case 400:
      return error.problem?.detail ?? 'Please check your input.'
    case 0:
      return 'The server is not reachable right now.'
    default:
      return 'The server had a problem. Please try again in a moment.'
  }
}
