# Keeping agent context lean

Goal: give assistants **only what they need** for the task at hand. Full style guides stay in `docs/`; load them when editing those files.

## Default load (most tasks)

1. Root [agents.md](../../agents.md) — pointers only.
2. [ascii-source.md](ascii-source.md) — when touching `src/` or `tests/`.
3. [docs/code_style.md](../../docs/code_style.md) — when writing C++ (do not duplicate in chat).

**Do not** auto-load: `drafts/archive/`, full draft bodies, or large vendored trees under `third_party/`.

## Load on demand

| Task                              | Read                                                                                         |
| --------------------------------- | -------------------------------------------------------------------------------------------- |
| User-visible UI / README          | [user-docs-sync.md](user-docs-sync.md) + target doc files only                               |
| Editing Markdown tables           | [markdown-tables.md](markdown-tables.md)                                                     |
| Specific issue/PR                 | One file under `drafts/issues/active/` or `drafts/prs/active/`                               |
| User-facing Markdown style        | [docs/doc_style.md](../../docs/doc_style.md)                                                 |
| Windows native CMake / MSBuild    | [windows-build.md](windows-build.md) (VS 2026) + root [README.md](../../README.md)            |
| Build / run instructions          | Root [README.md](../../README.md)                                                            |

## Draft hygiene (saves tokens long-term)

- **Archive** merged drafts; keep `active/` small (open work only).
- Use **frontmatter** + short bodies in archive files (see [github-drafts.md](github-drafts.md)).
- Prefer **GitHub issue/PR links** over pasting long draft bodies into rules.
- Drop scratch files (`*-pr-body.txt`, duplicate templates).

## Cursor / IDE rules

Keep personal rules minimal: point at `agents.md` and `agents/conventions/ascii-source.md`. Avoid copying whole style guides into global rules.

## What stays out of the repo

IDE configs (`.cursor/rules/`, etc.) — use repo `agents/` as the portable source of truth.
