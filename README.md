# tree-sitter-linkerscript

[![CI](https://github.com/grammar-grove/tree-sitter-linkerscript/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-linkerscript/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Linker Script, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Forked from [tree-sitter-grammars/tree-sitter-linkerscript](https://github.com/tree-sitter-grammars/tree-sitter-linkerscript) and detached from its fork network. Upstream changes are
merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced commit.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

## C preprocessor

Many scripts (`*.lds.S`, Zephyr `*.ld`) are preprocessed before `ld` reads them:

- Directive lines are kept as `preproc_directive`.
- An `#else` or `#elif` branch that opens or closes a brace of its own, or that repeats a section header whose `{`
  follows `#endif`, is one `preproc_alternative` node up to its `#endif`; only the first branch is parsed.
- An all-capitals macro that stands alone on a line, heads an output section, names its region, stands for a section
  attribute or program header flags, or supplies the `;` of an assignment is a `macro_call` or a `symbol`.
- `BEGIN_x(...)` and `END_x` around statements are a `macro_section`.

## Known limitations

The grammar does not run the preprocessor, so these can give errors or an approximate tree:

- A macro that opens a brace and is not named `BEGIN_x` with a matching `END_x`, and lower-case or mixed-case macros
  in the places above: nothing but the preprocessor tells them from a section or symbol name.
- A `>region` or `:phdr` that starts a line inside `SECTIONS` and does not follow an output section is read as the end
  of a section that an included file opened (`section_tail`): what it belongs to is only known after preprocessing.
- As in `ld`, spaces separate names from operators. `x+=1` is read as an assignment, although `ld` takes it for a file
  name inside an output section.
- Templates that a build system fills in, such as `${FLASH_SIZE}` in the Pico SDK, are not linker scripts.
- MRI-compatible scripts (`ld -c`) are a different language.

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## License

[MIT](LICENSE), with the upstream authors' copyright retained.
