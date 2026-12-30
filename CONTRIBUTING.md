# Contributing to Matchday

Thanks for helping. This page is the whole process; it takes five minutes to read.

## 1. Set up

- **Just run it:** README, "Run it with Docker" (needs only Git and Docker).
- **Work on the code:** [docs/development-setup.md](docs/development-setup.md)
  (WSL2/Ubuntu 24.04 or Linux, GCC 13+, CMake, vcpkg, Docker, Node.js LTS).
  Frontend only? Node.js and the Docker stack are enough: [docs/frontend.md](docs/frontend.md).

## 2. Pick or open an issue

Every change starts with an issue, so we agree on *what* before anyone writes code.
Issues marked **good first issue** stand on their own. Write "I'd like to work on this"
in the issue; then it can be assigned to you.

## 3. Branch or fork

- **With write access:** a branch in this repository.
- **Without:** fork it (`gh repo fork palash0216/MatchDay --clone`) and open the pull
  request from your fork.

Branch names: `feat/<issue>-short-name`, `fix/<issue>-short-name`,
`docs/<issue>-short-name`, e.g. `feat/100-frontend-image`.

## 4. Change it, with tests

- **Every fix gets a test that fails without the fix.** Run it once with the fix
  removed and see it fail; a test that cannot fail proves nothing.
- Behaviour changes update the docs in the same pull request (`docs/`, OpenAPI,
  README when it affects running the app).
- API changes: `docs/api/openapi.yaml` first, then `cd frontend && npm run api:types`.
- Formatting is not a discussion: `clang-format` (C++), Prettier (frontend). The
  checks below fail on unformatted code.

## 5. Check before the pull request

Run what touches your change:

| Changed | Run | Must show |
|---|---|---|
| backend | `cd backend && cmake --build --preset debug -j 2 && ctest --preset debug` | `100% tests passed` |
| frontend | `cd frontend && npm run check` | no errors; coverage and bundle size within budget |
| UI behaviour | `cd frontend && npm run e2e` | all passed |
| Dockerfiles, nginx config | `scripts/check-images.sh` and `frontend/docker/test-image.sh` | `images OK`, `image OK` |
| compose.yaml | `docker compose --profile app up -d --build && scripts/check-stack.sh` | `stack OK` |

From Phase 11 on, GitHub Actions runs the same checks on every pull request.

## 6. Commit and open the pull request

```bash
git add <the files you changed>
git status                      # nothing unexpected, never .env
git diff --cached               # read what you are about to commit
git commit -m "Short summary in the imperative

Closes #123"
git push -u origin "$(git branch --show-current)"
gh pr create --base main        # fill in the template
```

- One topic per pull request; `Closes #<issue>` links and closes the issue.
- The template asks what changed, why, and how you tested it. "Tests pass" is not a
  test description; say what you ran and what you saw.
- Review comments are about the code, not about you, in both directions.
- Pull requests are squash-merged: one commit per change on `main`.

## Secrets: never in Git, never in an issue

- **Never commit `.env`**, keys, tokens or passwords. `.env.example` holds placeholders
  only. Check `git status` and `git diff --cached` before every commit.
- **Never paste secrets** into issues, pull requests or chats, not even "just a test
  password". Logs you paste: look for passwords and tokens first.
- A secret that was committed or pasted is **burned**: rotate it (new value) at once.
  Deleting the commit is not enough; the old value stays in history and forks.
- Passwords never go on a command line (shell history, `ps`): use prompts, `.env`, or
  `docker run -e NAME` without a value.

Found a security problem? Do not open a public issue; contact the maintainer directly
(GitHub profile) and give them time to fix it.

## Questions

Ask in the issue. "I am stuck at X, I tried Y" is a perfectly good comment.
