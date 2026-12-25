import { admin, expect, hasAdmin, test } from './fixtures'

test.describe('login and logout', () => {
  test('a wrong password shows a message and clears the password field', async ({ page }) => {
    await page.goto('/login')
    // a new email each run: the backend allows 5 failures per email and minute
    await page.getByLabel('Email').fill(`nobody-${Date.now()}@example.org`)
    await page.getByLabel('Password').fill('definitely-wrong-password')
    await page.getByRole('button', { name: 'Log in' }).click()
    await expect(page.getByText('Email or password is wrong.')).toBeVisible()
    await expect(page.getByLabel('Password')).toHaveValue('')
  })

  test.describe('as admin', () => {
    test.skip(!hasAdmin, 'set E2E_ADMIN_EMAIL and E2E_ADMIN_PASSWORD (see e2e/README.md)')

    test('a protected page sends you to login and back again', async ({ page }) => {
      await page.goto('/admin/imports')
      await expect(page).toHaveURL(/\/login/)
      await page.getByLabel('Email').fill(admin.email)
      await page.getByLabel('Password').fill(admin.password)
      await page.getByRole('button', { name: 'Log in' }).click()
      await expect(page).toHaveURL('/admin/imports')
    })

    test('the session survives a reload; logout ends on the start page', async ({ page }) => {
      await page.goto('/login')
      await page.getByLabel('Email').fill(admin.email)
      await page.getByLabel('Password').fill(admin.password)
      await page.getByRole('button', { name: 'Log in' }).click()
      await expect(page).toHaveURL('/admin')

      await page.reload()
      await expect(page.getByRole('heading', { level: 1, name: 'Admin' })).toBeVisible()

      // the logout bug from #89: the guard used to redirect to /login first
      await page.getByRole('button', { name: 'Log out' }).click()
      await expect(page).toHaveURL('/')
      await expect(page.getByRole('heading', { level: 1, name: 'Seasons' })).toBeVisible()
      await expect(page.getByRole('link', { name: 'Admin' })).toHaveCount(0)

      await page.goto('/admin')
      await expect(page).toHaveURL(/\/login/) // the token is really gone
    })
  })
})
