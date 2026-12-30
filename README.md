# tree-sitter-jcl

[Tree-sitter](https://tree-sitter.github.io) grammar for z/OS JCL.

## What it handles

- **Card layout.** The statement ends at column 71; columns 72-80 become a
  `sequence_field` node. A nonblank in column 72 continues a comment.
- **Continuations.** After a comma (with interleaved `//*` cards), inside
  quoted strings (resuming in column 16), and at any blank of an `IF` condition.
- **In-stream data.** `DD *`, `DD DATA`, `XMIT` and `/*XMIT`, with their different
  terminators, and `DLM=`. Data without a `DD` gives an `implicit_sysin` node.
- **Symbols.** `&SYM`, `&SYM.`, `&SYM(1:3)`, also inside quoted strings, and
  temporary data sets (`&&TEMP`).
- **Conditions.** `IF` expressions as a tree, with operator precedence.
- **JES2** control statements (`/*JOBPARM`, ...).
- **Job scheduler directives.** `//*%OPC` lines (IBM Z Workload Scheduler, HCL
  Workload Automation for Z, formerly OPC and TWS) give `opc_directive` nodes,
  with their parameters and `COMP=` comparisons. Unknown directives stay
  comments, as for the scheduler.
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
- `DLM=` takes 2 to 18 characters. As in JES2, `//` still ends `DD *` data when
  `DLM=` is coded; use `DD DATA,DLM=` for data containing JCL.
- In conditions, `NOT` is evaluated first, then comparisons, then `AND` and `OR`,
  which have the same priority and go from left to right.

- An `//*%OPC` directive ends `DD *` data, as any `//` does for JES: the scheduler
  leaves its directives in the submitted job, as comments. Data after it is an
  `implicit_sysin`, which usually reveals a mistake: the generated `SYSIN` is a
  duplicate that the program never reads. Code another `// DD *` after the
  directive instead. `DD DATA` goes on across directives, and becomes several
  `instream_data` nodes.
- `%VAR` and `?VAR` scheduler variables are not recognized; they are plain text.

Except for the scheduler syntax, these follow the z/OS 3.2 *MVS JCL Reference*.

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

## Use in Zed

See [zed-jcl](zed-jcl/README.md).

## Use in maki

See [maki-jcl](maki-jcl/README.md).

## Use from Go

```go
parser := tree_sitter.NewParser()
defer parser.Close()
parser.SetLanguage(tree_sitter.NewLanguage(tree_sitter_jcl.Language()))
tree := parser.Parse(source, nil)
defer tree.Close()
```
