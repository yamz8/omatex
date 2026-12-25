# Omatex

An equation pad for [Omarchy](https://omarchy.org). Type LaTeX or Typst, see it
rendered as you type, and copy it as source, SVG or PNG.

![Omatex showing the Gaussian integral](docs/omatex.png)

- Copies have a transparent background or a filled one, in black, white, or any
  color you pick. The preview shows the copy as it will look; nothing in it comes
  from the desktop theme.
- A mistake is explained under the editor while the last good preview stays.
- LaTeX and Typst each keep their own text, and both are there on the next launch.
- A copy is still there to paste after you quit: Omatex stays in the background,
  without a window, until you copy something else.

## Shortcuts

| Key | Action |
| --- | --- |
| Ctrl+P | Copy PNG |
| Ctrl+G | Copy SVG |
| Ctrl+Shift+C | Copy source |
| Ctrl+L | Switch between LaTeX and Typst |
| Ctrl+I | Switch between black and white |
| Ctrl+T | Transparent or filled background |
| F1, Ctrl+? | Show or hide the shortcuts |
| Ctrl+Q, Ctrl+W | Quit |

## LaTeX support

Equations are rendered by [Typst](https://typst.app). LaTeX is converted for it by
[MiTeX](https://github.com/mitex-rs/mitex), which is bundled and covers most math
commands but not every package.

## Build

Needs `cmake`, a C++ compiler, Qt 6 (base, declarative, svg, wayland) and `typst`.

```sh
bin/build
bin/test
cmake --install build --prefix ~/.local
```

## License

MIT. The bundled MiTeX in `third_party/mitex` is Apache-2.0.
