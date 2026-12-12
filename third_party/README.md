# third_party - provenance policy

This tree is intentionally near-empty at Wave-0. Policy (normative):
`docs\architecture\folder-architecture.md` section 2.6.

- Most dependencies are system packages, CMake `find_package`, or
  `FetchContent` pins that land in the build tree (`<build>\_deps\`) -
  never copied here.
- The only committed contents allowed here are small generated/vendored
  micro-drops (e.g. the pinned `glad` drop) and `fmod\local\`
  (gitignored, operator-supplied proprietary SDK).
- Every directory under `third_party\` that contains committed files
  carries a `PROVENANCE.md`: upstream name, version/tag, URL, license,
  date added, and why it is vendored instead of fetched. No
  `PROVENANCE.md`, no commit.
- Old-tree vendored trees (Qt 4.8.5, Boost, SDL2, TBB, curl, Mesa, ...)
  are never carried verbatim; see the replacement table in the
  architecture doc, section 2.6.

See `PROVENANCE.md` in this folder for the per-drop provenance template.
