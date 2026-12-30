// Draws content/hud/sun.png and moon.png, the time of day screen's (ui/TimeScreen.h):
//
//     swift tools/hud/times.swift      (from the source tree's root)
//
// In the menus' ink on nothing, for the paper to show through, as drawn with a pen.
import AppKit

let kSize = 512.0
let ink = NSColor(srgbRed: 0.11, green: 0.09, blue: 0.075, alpha: 0.92)

func draw(_ name: String, _ body: (CGContext) -> Void) {
    let context = CGContext(data: nil, width: Int(kSize), height: Int(kSize), bitsPerComponent: 8, bytesPerRow: 0,
                            space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.translateBy(x: kSize / 2, y: kSize / 2)
    context.setFillColor(ink.cgColor)
    context.setStrokeColor(ink.cgColor)
    context.setLineCap(.round)
    body(context)
    let png = NSBitmapImageRep(cgImage: context.makeImage()!).representation(using: .png, properties: [:])!
    try! png.write(to: URL(fileURLWithPath: "content/hud/\(name).png"))
    print("content/hud/\(name).png")
}

// Lines across a shape, as a pen shades: closer together towards its darker side.
func hatch(_ c: CGContext, from: Double, to: Double, _ wide: Double) {
    c.setLineWidth(wide)
    var at = from, gap = 26.0
    while at < to {
        c.move(to: CGPoint(x: at - 260, y: -260))
        c.addLine(to: CGPoint(x: at + 260, y: 260))
        at += gap
        gap = max(gap * 0.93, 11)
    }
    c.strokePath()
}

draw("sun") { c in
    let disk = CGRect(x: -106, y: -106, width: 212, height: 212)
    c.saveGState()
    c.addEllipse(in: disk)
    c.clip()
    hatch(c, from: 0, to: 170, 5)
    c.restoreGState()
    c.setLineWidth(15)
    c.strokeEllipse(in: disk)
    // Rays, long and short by turns, tapering outwards.
    for i in 0..<16 {
        let long = i % 2 == 0
        c.saveGState()
        c.rotate(by: Double(i) * .pi / 8)
        let half = long ? 13.0 : 8.0, end = long ? 236.0 : 192.0
        c.move(to: CGPoint(x: 136, y: -half))
        c.addLine(to: CGPoint(x: end, y: 0))
        c.addLine(to: CGPoint(x: 136, y: half))
        c.closePath()
        c.fillPath()
        c.restoreGState()
    }
}

func star(_ c: CGContext, _ x: Double, _ y: Double, _ size: Double) {
    c.saveGState()
    c.translateBy(x: x, y: y)
    for i in 0..<8 {
        let r = i % 2 == 0 ? size : size * 0.24, a = Double(i) * .pi / 4 + .pi / 2
        let p = CGPoint(x: r * cos(a), y: r * sin(a))
        if i == 0 { c.move(to: p) } else { c.addLine(to: p) }
    }
    c.closePath()
    c.fillPath()
    c.restoreGState()
}

draw("moon") { c in
    let whole = CGPath(ellipseIn: CGRect(x: -216, y: -206, width: 412, height: 412), transform: nil)
    let bite = CGPath(ellipseIn: CGRect(x: -96, y: -122, width: 372, height: 372), transform: nil)
    let crescent = whole.subtracting(bite)
    c.saveGState()
    c.addPath(crescent)
    c.clip()
    hatch(c, from: -170, to: 330, 5)
    c.restoreGState()
    c.setLineWidth(15)
    c.setLineJoin(.round)
    c.addPath(crescent)
    c.strokePath()
    star(c, 62, 96, 58)
    star(c, 158, -10, 34)
    star(c, 176, 172, 26)
}
