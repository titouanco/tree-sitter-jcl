# JCL for Zed

Highlighting, bracket matching and outline for z/OS JCL, using the grammar of
this repository.

## Install as a dev extension

Zed needs Rust installed through `rustup`, and `git` must be able to fetch this
repository over HTTPS.

Run `zed: install dev extension` in Zed and choose the `zed-jcl` folder. In case
of trouble, see `zed: open log`.

## Settings

```json
"languages": {
  "JCL": {
    "wrap_guides": [11, 15, 71, 80],
    "hard_tabs": false,
    "format_on_save": "off",
    "remove_trailing_whitespace_on_save": false
  }
}
```

Each guide is drawn after the given column: 11 is just before column 12, where
operations usually start, 15 just before column 16, 71 at the end of the
statement area, and 80 at the end of the card.

## Updating the grammar

Zed uses the commit given by `rev` in `extension.toml`, not the working copy.
After pushing a grammar change, update `rev`, copy `queries/highlights.scm` to
`languages/jcl/` if it changed, and rebuild the extension in Zed.
