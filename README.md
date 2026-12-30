# tree-sitter-jcl

[Tree-sitter](https://tree-sitter.github.io) grammar for z/OS JCL.

## What it handles

- **Card layout.** The statement ends at column 71; columns 72-80 become a
  `sequence_field` node. A nonblank in column 72 continues a comment.
- **Continuations.** After a comma (with interleaved `//*` cards), inside
  quoted strings (resuming in column 16), and at any blank of an `IF` condition.
- **In-stream data.** `DD *`, `DD DATA` and `XMIT`, with their different
  terminators, and `DLM=`. Data without a `DD` gives an `implicit_sysin` node.
- **Symbols.** `&SYM`, `&SYM.`, `&SYM(1:3)`, also inside quoted strings, and
  temporary data sets (`&&TEMP`).
- **Conditions.** `IF` expressions as a tree, with operator precedence.
- **JES2** control statements (`/*JOBPARM`, ...).
- **French code pages.** In 297/1147, `$ # @` display as `$ £ à`, and `| ¬` as
  `! ^`. Both forms are accepted.

## Choices worth knowing

- Parameters are generic `keyword_parameter` nodes. The grammar does not check
  which keywords a statement accepts, nor lengths.
- Statements form a flat list: steps, procedures and `IF` blocks are not nested,
  since members are often fragments.
- An unknown operator is parsed as an MVS command (`// F CICS,'...'`), so a
  misspelled `EXEC` gives an `operator_command`, not an error.
- JES3 statements (`//*MAIN`) are plain comments.
- `DLM=` accepts up to 18 characters.
- In conditions, `NOT` binds tightest, then comparisons, `AND`, `OR`.

## Development

```sh
tree-sitter generate                     # after changing grammar.js
tree-sitter test
tree-sitter parse examples/sample.jcl
tree-sitter highlight examples/sample.jcl
```

`src/scanner.c` does nearly all the lexing, because nearly everything depends on
columns.

Go does not notice changes to the C sources (they are included from outside the
package), so force a rebuild when testing the binding: `go test -a ./...`.

## Use from Go

```go
parser := tree_sitter.NewParser()
defer parser.Close()
parser.SetLanguage(tree_sitter.NewLanguage(tree_sitter_jcl.Language()))
tree := parser.Parse(source, nil)
defer tree.Close()
```
