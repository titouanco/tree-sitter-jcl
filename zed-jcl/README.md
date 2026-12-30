# JCL for Zed

Highlighting, bracket matching and outline for z/OS JCL, using the grammar of
this repository.

## Install as a dev extension

Zed needs Rust installed through `rustup`.

This repository uses SHA-256 commit IDs, which Zed's own `git init` and
`git fetch` do not handle by default. Clone the grammar where Zed expects it,
from the root of this repository:

```sh
git clone https://github.com/titouanco/tree-sitter-jcl zed-jcl/grammars/jcl
```

Then run `zed: install dev extension` in Zed and choose the `zed-jcl` folder. In
case of trouble, see `zed: open log`.

## Settings

```json
"languages": {
  "JCL": {
    "wrap_guides": [71, 80],
    "hard_tabs": false,
    "format_on_save": "off",
    "remove_trailing_whitespace_on_save": false
  }
}
```

## Updating the grammar

Zed uses the commit given by `rev` in `extension.toml`, not the working copy.
After pushing a grammar change, update `rev`, copy `queries/highlights.scm` to
`languages/jcl/` if it changed, and rebuild the extension in Zed.
