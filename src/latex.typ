// LaTeX through MiTeX, with the definitions of its 0.2.8 that go wrong in
// Typst 0.15 replaced, so third_party/mitex stays as it was published.
#import "/lib.typ": mitex-convert, mitex-scope

// MiTeX's own frames are always black; these take the equation's color.
#let framed(inset) = it => context box(stroke: 0.5pt + text.fill, inset: inset, $it$)

#let fixes = (
  // MiTeX wraps these in a block set as an operator, whose height is wrong:
  // nested ones lost their first line's tops, and braces grew too tall.
  aligned: (..args) => if args.pos().len() > 0 {
    math.mat(delim: none, box(math.equation(block: true, args.pos().sum())))
  },
  boxed: framed(6pt),
  fbox: framed(3pt),
  // Typst no longer takes "||" for one delimiter.
  Vmatrix: math.mat.with(delim: "‖"),
  xcancel: math.cancel.with(cross: true),
)

// \& and \$ in text come out as the words "amp" and "dollar", so they travel
// through the conversion as characters no equation has.
#let text-command = regex("\\\\(text|mbox|textbf|textit|textrm|textsf|texttt)\\{[^{}]*\\}")
#let prepare(source) = {
  source
    .replace(text-command, found => found.text.replace("\\&", "\u{E000}").replace("\\$", "\u{E001}"))
    .replace(regex("\\\\mbox\\b"), "\\text")
    // The extra space in \\[4pt] would be printed.
    .replace(regex("\\\\\\\\\\[\\s*-?[0-9.]+\\s*(pt|em|ex|mm|cm|in|mu|pc)\\s*\\]"), "\\\\")
}

#let latex(source) = {
  // LaTeX has its own quotes, and Typst's turned an apostrophe the wrong way.
  set smartquote(enabled: false)
  let converted = mitex-convert(prepare(source)).replace("\u{E000}", "&").replace("\u{E001}", "\\$")
  math.equation(block: true, eval("$" + converted + "$", scope: mitex-scope + fixes))
}
