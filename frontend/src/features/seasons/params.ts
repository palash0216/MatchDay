import { useParams } from 'react-router'

/** "3" -> 3; anything else (abc, 0, -1, 1.5, 007) -> undefined */
export function parseId(value: string | undefined): number | undefined {
  if (value === undefined || !/^[1-9]\d{0,15}$/.test(value)) return undefined
  return Number(value)
}

export function useSeasonId(): number | undefined {
  return parseId(useParams().seasonId)
}
