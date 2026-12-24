// Renders content/stickers/src/*.svg to the PNGs the game draws on uniforms
// (docs/port/stickers-plan.md):
//
//     swift tools/stickers/render.swift [NAME...]      (from the source tree's root)
//
// Each is 512 pixels on its long side, with 32 clear ones on every side (the
// game counts on them: platform/src/stickers_file.h). WebKit draws the SVGs,
// since the system's own reader gets the 101st's and the Rangers' wrong. Then
// they're made to look like cloth: a fine weave, and the unit patches' flat
// screen colors toned down. Clear pixels get their neighbors' color, so the
// edges have no dark rim when filtered.
import AppKit
import ImageIO
import WebKit

let kLong = 448, kMargin = 32
let kFlat: Set<String> = ["101st-airborne", "82nd-airborne", "2nd-rangers"]
// Paint on wood instead: how much of it is worn off.
let kPaint: [String: Float] = ["ammo": 0.22, "ammo-used": 0.62]
let source = URL(fileURLWithPath: "content/stickers/src"), output = URL(fileURLWithPath: "content/stickers")

func fail(_ text: String) -> Never {
    FileHandle.standardError.write((text + "\n").data(using: .utf8)!)
    exit(1)
}

// The drawing's size, from the svg element's width and height.
func size(of svg: String) -> (Double, Double)? {
    guard let start = svg.range(of: "<svg"), let end = svg.range(of: ">", range: start.upperBound..<svg.endIndex) else { return nil }
    let tag = String(svg[start.lowerBound..<end.upperBound])
    func number(_ name: String) -> Double? {
        guard let r = tag.range(of: "\\s\(name)=\"[0-9.]+", options: .regularExpression) else { return nil }
        return Double(tag[r].split(separator: "\"")[1])
    }
    guard let w = number("width"), let h = number("height") else { return nil }
    return (w, h)
}

// Straight-alpha RGBA of `image`, `w` x `h` at (kMargin, kMargin) of a clear picture.
func pixels(_ image: CGImage, _ w: Int, _ h: Int) -> [Float] {
    let W = w + 2 * kMargin, H = h + 2 * kMargin
    var bytes = [UInt8](repeating: 0, count: W * H * 4)
    let context = CGContext(data: &bytes, width: W, height: H, bitsPerComponent: 8, bytesPerRow: W * 4,
                            space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.interpolationQuality = .high
    context.draw(image, in: CGRect(x: kMargin, y: kMargin, width: w, height: h))
    var out = [Float](repeating: 0, count: W * H * 4)
    for i in 0..<W * H {
        let a = Float(bytes[i * 4 + 3]) / 255
        out[i * 4 + 3] = a
        for c in 0..<3 where a > 0 { out[i * 4 + c] = min(Float(bytes[i * 4 + c]) / 255 / a, 1) }
    }
    return out
}

func cloth(_ p: inout [Float], _ W: Int, _ H: Int, flat: Bool) {
    for y in 0..<H {
        for x in 0..<W {
            let i = (y * W + x) * 4
            var noise = UInt32(truncatingIfNeeded: x &* 374761393 &+ y &* 668265263)
            noise = (noise ^ (noise >> 13)) &* 1274126177
            let grain = Float((noise ^ (noise >> 16)) & 255) / 255 - 0.5
            let twill = sin(Float(x + y) * 2 * .pi / 5) * 0.5
            let shade = 1 + 0.05 * grain + 0.06 * twill
            let gray = 0.3 * p[i] + 0.59 * p[i + 1] + 0.11 * p[i + 2]
            for c in 0..<3 {
                var v = p[i + c]
                if flat { v = (gray + (v - gray) * 0.7) * 0.58 + 0.04 }
                p[i + c] = min(max(v * shade, 0), 1)
            }
        }
    }
}

// Stenciled paint: worn along the grain (across the picture), rough at its edges.
func paint(_ p: inout [Float], _ W: Int, _ H: Int, worn: Float) {
    func random(_ x: Int, _ y: Int) -> Float {
        var n = UInt32(truncatingIfNeeded: x &* 374761393 &+ y &* 668265263)
        n = (n ^ (n >> 13)) &* 1274126177
        return Float((n ^ (n >> 16)) & 0xFFFF) / 65535
    }
    func smooth(_ x: Float, _ y: Float) -> Float {
        let i = Int(x.rounded(.down)), j = Int(y.rounded(.down))
        var u = x - Float(i), v = y - Float(j)
        u = u * u * (3 - 2 * u)
        v = v * v * (3 - 2 * v)
        let top = random(i, j) * (1 - u) + random(i + 1, j) * u, low = random(i, j + 1) * (1 - u) + random(i + 1, j + 1) * u
        return top * (1 - v) + low * v
    }
    for y in 0..<H {
        for x in 0..<W {
            let i = (y * W + x) * 4, a = p[i + 3]
            if a == 0 { continue }
            let X = Float(x), Y = Float(y)
            let grain = 0.5 * smooth(X / 60, Y / 5) + 0.3 * smooth(X / 14 + 90, Y / 2.5) + 0.2 * smooth(X / 40 + 7, Y / 40 + 31)
            let left = min(max((grain - worn + 0.12) / 0.24, 0), 1)
            p[i + 3] = a * left * (worn > 0.5 ? 0.7 : 0.94)
            for c in 0..<3 { p[i + c] = min(max(p[i + c] * (0.92 + 0.12 * random(x, y)), 0), 1) }
        }
    }
}

// Spreads the colors into the clear pixels.
func spread(_ p: inout [Float], _ W: Int, _ H: Int) {
    var known = (0..<W * H).map { p[$0 * 4 + 3] > 0.02 }
    var edge = (0..<W * H).filter { known[$0] }
    while !edge.isEmpty {
        var next = [Int]()
        for i in edge {
            let x = i % W, y = i / W
            for (dx, dy) in [(1, 0), (-1, 0), (0, 1), (0, -1)] where x + dx >= 0 && x + dx < W && y + dy >= 0 && y + dy < H {
                let j = (y + dy) * W + x + dx
                if !known[j] {
                    known[j] = true
                    for c in 0..<3 { p[j * 4 + c] = p[i * 4 + c] }
                    next.append(j)
                }
            }
        }
        edge = next
    }
}

func write(_ p: [Float], _ W: Int, _ H: Int, to url: URL) {
    let data = Data(p.map { UInt8(($0 * 255).rounded()) })
    let image = CGImage(width: W, height: H, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: W * 4,
                        space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
                        provider: CGDataProvider(data: data as CFData)!, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
    let to = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil)!
    CGImageDestinationAddImage(to, image, nil)
    if !CGImageDestinationFinalize(to) { fail("can't write \(url.path)") }
}

final class Renderer: NSObject, WKNavigationDelegate {
    let web = WKWebView(frame: NSRect(x: 0, y: 0, width: 1024, height: 1024))
    var window: NSWindow!
    var names: [String]
    var w = 0, h = 0

    init(_ names: [String]) {
        self.names = names
        super.init()
        web.navigationDelegate = self
        web.setValue(false, forKey: "drawsBackground")
        window = NSWindow(contentRect: NSRect(x: -5000, y: -5000, width: 1024, height: 1024), styleMask: .borderless,
                          backing: .buffered, defer: false)
        window.contentView!.addSubview(web)
    }

    func next() {
        guard let name = names.first else { exit(0) }
        guard let text = try? String(contentsOf: source.appendingPathComponent(name + ".svg"), encoding: .utf8), let (sw, sh) = size(of: text) else {
            fail("can't read \(name).svg")
        }
        let k = Double(kLong) / max(sw, sh)
        (w, h) = (Int((sw * k).rounded()), Int((sh * k).rounded()))
        web.frame = NSRect(x: 0, y: 0, width: w * 2, height: h * 2)
        let drawing = Data(text.utf8).base64EncodedString()
        web.loadHTMLString("<body style='margin:0;background:transparent'><img style='width:\(w * 2)px;height:\(h * 2)px;display:block' src='data:image/svg+xml;base64,\(drawing)'></body>", baseURL: nil)
    }

    func webView(_ view: WKWebView, didFinish navigation: WKNavigation!) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) {
            let wanted = WKSnapshotConfiguration()
            wanted.rect = self.web.bounds
            self.web.takeSnapshot(with: wanted) { image, error in
                var all = NSRect(origin: .zero, size: image?.size ?? .zero)
                guard let shot = image?.cgImage(forProposedRect: &all, context: nil, hints: nil) else { fail("\(String(describing: error))") }
                let name = self.names.removeFirst(), W = self.w + 2 * kMargin, H = self.h + 2 * kMargin
                var p = pixels(shot, self.w, self.h)
                spread(&p, W, H)
                if let worn = kPaint[name] {
                    paint(&p, W, H, worn: worn)
                } else {
                    cloth(&p, W, H, flat: kFlat.contains(name))
                }
                write(p, W, H, to: output.appendingPathComponent(name + ".png"))
                print("\(name).png \(W) x \(H)")
                self.next()
            }
        }
    }
}

var names = Array(CommandLine.arguments.dropFirst())
if names.isEmpty {
    names = ((try? FileManager.default.contentsOfDirectory(atPath: source.path)) ?? []).filter { $0.hasSuffix(".svg") }.map { String($0.dropLast(4)) }.sorted()
}
if names.isEmpty { fail("no SVGs in \(source.path): run it from the source tree's root") }
let app = NSApplication.shared
app.setActivationPolicy(.prohibited)
let renderer = Renderer(names)
renderer.next()
DispatchQueue.main.asyncAfter(deadline: .now() + 60) { fail("timed out") }
app.run()
