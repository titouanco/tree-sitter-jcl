# JCL for maki

A [maki](https://maki.sh) language pack: its `index` tool shows the jobs, steps,
DD statements and `//*%OPC` directives of a JCL file, with their line numbers.

## Install

From the root of this repository, build the grammar with the tree-sitter CLI
0.26 or newer, then link the pack where maki looks for packages:

```sh
mkdir -p maki-jcl/parser ~/.local/share/maki/site/pack/local/start
tree-sitter build --wasm -o maki-jcl/parser/jcl.wasm
ln -s "$PWD/maki-jcl" ~/.local/share/maki/site/pack/local/start/maki-jcl
```

Check it, without any model or API key:

```sh
maki index examples/sample.jcl
```

After a grammar change, build again and run `/reload` in maki.

## Limits

- Only `.jcl` and `.jclproc` files are recognised, in upper or lower case. To add
  others, change `plugin/jcl.lua`.
- maki refuses files that are not UTF-8. Convert them first, for example with
  `iconv -f ISO-8859-1 -t UTF-8`.
