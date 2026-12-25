// LaTeX through MiTeX, with what its 0.2.8 gets wrong in Typst 0.15 drawn
// here instead, so third_party/mitex stays as it was published. latex.cpp
// prepares the source, and passes what MiTeX has no word for as an array whose
// column text is a code: a letter for the kind, then what that kind needs.
#import "/lib.typ": mitex-convert, mitex-scope

// MiTeX's own frames are always black; these take the equation's color.
// Without leading, a tall equation takes its whole height in the line, and the
// frame clears it.
#let framed(inset, size) = it => context box(stroke: 0.5pt + text.fill, inset: inset, {
  set par(leading: 0pt)
  $size(it)$
})

#let plain(it) = if type(it) == str {
  it
} else if it.has("children") {
  it.children.map(plain).join("")
} else if it.has("text") {
  it.text
} else {
  ""
}

#let length-of(it) = {
  let written = plain(it).replace("−", "-").replace(regex("\\s"), "")
  // A mu is an eighteenth of an em, and an ex is about half of one.
  if written.ends-with("mu") { float(written.slice(0, -2)) / 18 * 1em }
  else if written.ends-with("ex") { float(written.slice(0, -2)) * 0.45em }
  else { eval(written) }
}

#let mark = $&$.body
#let delimiters = (
  n: none, p: "(", b: "[", B: "{", v: "|", V: "‖",
  L: ("{", none), R: (none, "}"),
)

// A matrix with a side for each column to keep to, and rules.
#let grid-of(code, rows) = {
  let (columns, ..rules) = code.slice(3).split("H")
  let sides = columns.replace("I", "").clusters()
  let count = calc.max(1, ..rows.map(row => row.len()))
  let vertical = ()
  let passed = 0
  for c in columns.clusters() {
    if c == "I" { vertical.push(calc.min(passed, count)) } else { passed += 1 }
  }
  let horizontal = if rules.len() > 0 {
    rules.first().clusters().enumerate().filter(((_, on)) => on == "1").map(((i, _)) => calc.min(i, rows.len()))
  } else { () }
  // Typst runs rules along the edge past each other, so those are the sides of
  // a box, and the cells beside them make the room a gap makes inside.
  let edges = (left: 0 in vertical, right: count in vertical, top: 0 in horizontal, bottom: rows.len() in horizontal)
  let room = box(width: 0pt, height: 0.15em)
  let cells = rows.enumerate().map(((y, row)) => range(count).map(x => {
    let it = row.at(x, default: none)
    // LaTeX keeps a cell's size wherever the array is.
    it = if code.at(2) == "d" { math.display(it) } else { math.inline(it) }
    if edges.top and y == 0 or edges.bottom and y == rows.len() - 1 {
      it = math.attach(math.limits(it), t: if edges.top and y == 0 { room }, b: if edges.bottom and y == rows.len() - 1 { room })
    }
    if edges.left and x == 0 { it = h(0.5em) + it }
    if edges.right and x == count - 1 { it = it + h(0.5em) }
    let side = sides.at(x, default: "c")
    if side == "l" { mark + it } else if side == "r" { it + mark } else { it }
  }))
  let inside(places, end) = places.dedup().filter(at => at > 0 and at < end)
  context {
    let rule = 0.5pt + text.fill
    let drawn = math.mat(
      delim: delimiters.at(code.at(1)),
      column-gap: 1em,
      row-gap: if code.at(2) == "d" { 0.6em } else if horizontal.len() > 0 { 0.4em } else { 0.25em },
      augment: if vertical.len() + horizontal.len() > 0 {
        (vline: inside(vertical, count), hline: inside(horizontal, rows.len()), stroke: rule)
      },
      ..cells,
    )
    if true in edges.values() {
      let sides = edges.pairs().map(((side, on)) => (side, if on { rule })).to-dict()
      drawn = math.mat(delim: none, box(stroke: sides, math.equation(block: true, drawn)))
    }
    drawn
  }
}

// The first line at the left, the last at the right, the rest between.
#let multline(rows) = context {
  let drawn = rows.map(row => math.equation(block: true, row.join()))
  let width = calc.max(..drawn.map(it => measure(it).width)) + if rows.len() > 1 { 4em.to-absolute() } else { 0pt }
  box(width: width, stack(spacing: 0.7em, ..drawn.enumerate().map(((i, it)) => {
    align(if i == 0 { left } else if i == rows.len() - 1 { right } else { center }, box(it))
  })))
}

#let arrows = (
  xleftarrow: math.arrow.l, xrightarrow: math.arrow.r,
  xLeftarrow: math.arrow.l.double, xRightarrow: math.arrow.r.double,
  xleftrightarrow: math.arrow.l.r, xLeftrightarrow: math.arrow.l.r.double,
  xhookleftarrow: math.arrow.l.hook, xhookrightarrow: math.arrow.r.hook,
  xtwoheadleftarrow: math.arrow.l.twohead, xtwoheadrightarrow: math.arrow.r.twohead,
  xleftharpoonup: math.harpoon.lt, xrightharpoonup: math.harpoon.rt,
  xleftharpoondown: math.harpoon.lb, xrightharpoondown: math.harpoon.rb,
  xleftrightharpoons: math.harpoons.ltrb, xrightleftharpoons: math.harpoons.rtlb,
  xtofrom: math.arrows.rl, xmapsto: math.arrow.r.bar, xlongequal: math.eq,
)

#let array(arg0: none, ..args) = {
  let code = plain(arg0).replace(regex("\\s"), "")
  let rows = args.pos()
  if rows.len() == 0 { rows = (none,) }
  // Only a table of more than one row arrives as rows.
  if type(rows.first()) != std.array { rows = (rows,) }
  // MiTeX ends some cells with a character of no width.
  let kind = code.first(default: "A")
  if kind == "X" {
    let (above, below) = (rows.first().at(0), rows.first().at(1, default: none))
    let room(it) = $med it med$
    math.class("relation", math.attach(math.limits(math.stretch(arrows.at(code.slice(1)))), t: room(above), b: room(below)))
  } else if kind == "M" {
    multline(rows)
  } else if kind == "K" {
    // As deep as a line usually is, and the space asked for.
    context {
      let deep = 0.3em.to-absolute() + length-of(code.slice(1)).to-absolute()
      box(width: 0pt, height: deep, baseline: deep)
    }
  } else if kind == "S" {
    let side = code.at(1, default: "c")
    math.mat(delim: none, row-gap: 0.15em, ..rows.map(row => (if side == "l" { mark + row.join() } else { row.join() },)))
  } else {
    grid-of(code, rows)
  }
}

// Typst's math drops a space between a digit and a brace that come as pieces,
// so text with nothing else in it goes in as one.
#let whole-text(it) = {
  if type(it) == content and it.has("children") and it.children.all(part => part == [ ] or part.has("text")) {
    it.children.map(part => if part == [ ] { " " } else { part.text }).join()
  } else {
    it
  }
}

#let fixes = (
  textmath: whole-text,
  // MiTeX wraps these in a block set as an operator, whose height is wrong:
  // nested ones lost their first line's tops, and braces grew too tall.
  aligned: (..args) => if args.pos().len() > 0 {
    math.mat(delim: none, box(math.equation(block: true, args.pos().sum())))
  },
  mitexarray: array,
  boxed: framed(6pt, math.display),
  fbox: framed(3pt, math.inline),
  // Upright, as LaTeX has it.
  sans: it => math.upright(math.sans(it)),
  xcancel: math.cancel.with(cross: true),
  hspace: it => h(length-of(it)),
)

#let latex(source) = {
  // LaTeX has its own quotes, and Typst's turned an apostrophe the wrong way.
  set smartquote(enabled: false)
  let converted = mitex-convert(source)
    .replace(regex("[\u{E002}-\u{E008}]"), found => "\\" + "&${}%#_".at(found.text.to-unicode() - 0xE002))
    // Typst keeps the spaces MiTeX writes around a bar, and grows a bare pair.
    .replace(regex(" *\u{E000} *"), "\\|")
    .replace(regex(" *\u{E001} *"), "\\‖")
  math.equation(block: true, eval("$" + converted + "$", scope: mitex-scope + fixes))
}
