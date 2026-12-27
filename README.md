# Omatex

An equation pad for [Omarchy](https://omarchy.org). Type LaTeX or Typst, see it
rendered as you type, and copy it as source, SVG or PNG.

![Typing equations in LaTeX and Typst, changing their colors, and copying one as a PNG](docs/demo.gif)

- The equation and its background can each be black, white or any color, and the
  background can be transparent. The preview shows the copy as it will look; nothing
  in it comes from the desktop theme.
- A mistake is explained under the editor while the last good preview stays. LaTeX
  that draws but is probably wrong, such as `x^10` or a missing `\end`, gets a warning.
- Copies paste at 12pt, the size of ordinary text, in apps that read a PNG's
  resolution. PNGs have 600 pixels to the inch, so they can be enlarged.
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
| Alt+arrows | Scroll an equation too large to fit |
| F1, Ctrl+? | Show or hide the shortcuts |
| Ctrl+Q, Ctrl+W | Quit |

## LaTeX support

Equations are rendered by [Typst](https://typst.app) (tested with 0.15.1). LaTeX is
converted for it by [MiTeX](https://github.com/mitex-rs/mitex), which is bundled,
after Omatex has rewritten what MiTeX doesn't know. That covers everyday math, the
amsmath environments, `\tag`, ruled arrays, `\newcommand` and `\def`, and xcolor's
names and mixes (`red!50!blue`).

- A command it doesn't know is reported as an error. That includes other packages'
  commands, such as mhchem's `\ce` and siunitx's `\SI`.
- `\cline` and unknown color names are left out, and the window says so.
- Double rules in an `array` are drawn as one.
- Tags follow their equation, since a copy has no page margin to put them at.

In Typst, a stroke given only a width, as in `#box(stroke: 1pt)`, is black whatever
the color picked. An equation can `#import` a published
package, which Typst downloads.

## Build

Needs `cmake`, a C++ compiler, Qt 6 (base, declarative, svg, wayland) and `typst`.

```sh
bin/build
bin/test
cmake --install build --prefix ~/.local
```

## License

MIT. The bundled MiTeX in `third_party/mitex` is Apache-2.0.
