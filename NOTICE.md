# Notices

- **Dither** (https://github.com/sifi11/dither-design), MIT, Copyright (c) 2026 sifi11 and
  Ember2819. Skyhand's look follows Dither: its design tokens are vendored unmodified
  in `share/dither/dither.tokens.json` (from commit 94f4ce1), `src/dither.cpp` ports its
  mode derivation, springs and Bayer matrix from `scripts/build-tokens.mjs` and
  `web/src/core/bayer.js`, and the shape set in `src/shapes.cpp` is ported from
  `web/src/core/shapes.js`.
- **Geist** and **Geist Mono** (https://github.com/vercel/geist-font), SIL Open Font
  License 1.1, Copyright 2024 The Geist Project Authors. Bundled unmodified in
  `share/fonts/` (as Dither ships them), with their licence in `share/fonts/OFL.txt`.
