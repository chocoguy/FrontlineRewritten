// Makes the HUD's pictures (content/hud/*.png) from the originals in
// content/hud/src:
//
//     swift tools/hud/clean.swift            all of them
//     swift tools/hud/clean.swift grenade    just that one
//
// - The pale fringe left from cutting a picture out is peeled off: pale, gray
//   pixels that can be reached from the outside, no deeper than `fringe`, and
//   for some, nearly white ones however deep (between two cartridges). Pale
//   pixels inside (a highlight on brass) can't be reached, so they stay.
// - What's empty around it is cut away, so the HUD can size and place it by
//   what's seen.
// - It's made at most 512 pixels high or wide (the logo 1024).
// - Empty pixels take the color of the nearest edge, so that smaller versions
//   of the picture have no dark or pale rim.
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

/// How a picture is cleaned: how deep its fringe goes, in the original's pixels
/// (0: it has none), and how dark a gray still counts as fringe.
struct Clean {
    var fringe = 26
    var pale = 150
    /// From here up, a gray is fringe at any depth (256: none is).
    var white = 256
    /// Columns of the original with fringe shut in between two things.
    var pockets: [ClosedRange<Int>] = []
    /// The most pixels it's made, high or wide.
    var largest = 512
}
let pictures: [String: Clean] = [
    // (The rifle rounds' highlight is open at the base: a deep peel would take it.)
    "BARSTGShell": Clean(fringe: 22), "RifleShell": Clean(fringe: 22),
    "PistolShell": Clean(white: 205), "smgshell": Clean(white: 170, pockets: [390...398, 626...634]),
    "shotgunshell": Clean(), "bazookashell": Clean(fringe: 8, pale: 170),
    "stickgrenade": Clean(fringe: 10, pale: 200),
    "grenade": Clean(fringe: 5, pale: 215), "fakeID": Clean(fringe: 0), "logo": Clean(fringe: 0, largest: 1024),
]

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data((message + "\n").utf8))
    exit(1)
}

/// RGBA, straight alpha.
struct Picture {
    var width, height: Int
    var rgba: [UInt8]

    init(width: Int, height: Int) {
        (self.width, self.height) = (width, height)
        rgba = [UInt8](repeating: 0, count: width * height * 4)
    }

    static let space = CGColorSpace(name: CGColorSpace.sRGB)!
    static let layout = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue

    /// `image` at this size.
    init(_ image: CGImage, width: Int, height: Int) {
        self.init(width: width, height: height)
        rgba.withUnsafeMutableBytes { bytes in
            let context = CGContext(data: bytes.baseAddress, width: width, height: height, bitsPerComponent: 8,
                                    bytesPerRow: width * 4, space: Self.space, bitmapInfo: Self.layout)!
            context.interpolationQuality = .high
            context.draw(image, in: CGRect(x: 0, y: 0, width: width, height: height))
        }
        for i in stride(from: 0, to: rgba.count, by: 4) where rgba[i + 3] != 0 && rgba[i + 3] != 255 {
            for c in 0..<3 {
                rgba[i + c] = UInt8(min(255, (Int(rgba[i + c]) * 255 + Int(rgba[i + 3]) / 2) / Int(rgba[i + 3])))
            }
        }
    }

    /// With `alpha` last and straight, or multiplied in.
    func image(premultiplied: Bool) -> CGImage {
        var bytes = rgba
        if premultiplied {
            for i in stride(from: 0, to: bytes.count, by: 4) {
                for c in 0..<3 {
                    bytes[i + c] = UInt8((Int(bytes[i + c]) * Int(bytes[i + 3]) + 127) / 255)
                }
            }
        }
        let info = (premultiplied ? CGImageAlphaInfo.premultipliedLast : .last).rawValue
            | CGBitmapInfo.byteOrder32Big.rawValue
        return CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                       space: Self.space, bitmapInfo: CGBitmapInfo(rawValue: info),
                       provider: CGDataProvider(data: Data(bytes) as CFData)!, decode: nil, shouldInterpolate: false,
                       intent: .defaultIntent)!
    }

    func neighbors(_ i: Int) -> [Int] {
        let x = i % width, y = i / width
        var near: [Int] = []
        if x > 0 { near.append(i - 1) }
        if x < width - 1 { near.append(i + 1) }
        if y > 0 { near.append(i - width) }
        if y < height - 1 { near.append(i + width) }
        return near
    }

    /// Peels the fringe off, from the outside in.
    mutating func peel(_ clean: Clean) {
        // The haze around it goes first, however deep: it isn't a layer of the
        // fringe. (Inside, the drawing has see-through seams, which stay.)
        var haze = (0..<width * height).filter { rgba[$0 * 4 + 3] == 0 }
        while let i = haze.popLast() {
            for n in neighbors(i) where rgba[n * 4 + 3] != 0 && rgba[n * 4 + 3] < 200 {
                rgba[n * 4 + 3] = 0
                haze.append(n)
            }
        }
        func isFringe(_ i: Int, from pale: Int) -> Bool {
            let r = Int(rgba[i * 4]), g = Int(rgba[i * 4 + 1]), b = Int(rgba[i * 4 + 2])
            return min(r, g, b) >= pale && max(r, g, b) - min(r, g, b) <= 40
        }
        // (What's outside the picture counts as empty too.)
        var edge = (0..<width * height).filter { i in
            let x = i % width, y = i / width
            return rgba[i * 4 + 3] == 0 || ((x == 0 || y == 0 || x == width - 1 || y == height - 1) && isFringe(i, from: clean.pale))
        }
        edge += (0..<width * height).filter { i in
            clean.pockets.contains { $0.contains(i % width) } && rgba[i * 4 + 3] != 0 && isFringe(i, from: 225)
        }
        edge.forEach { rgba[$0 * 4 + 3] = 0 }
        var depth = 0
        while !edge.isEmpty {
            let pale = depth < clean.fringe ? clean.pale : clean.white
            var next: [Int] = []
            for i in edge {
                for n in neighbors(i) where rgba[n * 4 + 3] != 0 && isFringe(n, from: pale) {
                    rgba[n * 4 + 3] = 0
                    next.append(n)
                }
            }
            edge = next
            depth += 1
        }
        // One pixel more, where the fringe was blended into the picture.
        let rim = (0..<width * height).filter { i in
            rgba[i * 4 + 3] != 0 && neighbors(i).contains { rgba[$0 * 4 + 3] == 0 }
        }
        rim.forEach { rgba[$0 * 4 + 3] = 0 }
        // Crumbs the peeling left standing by themselves.
        var label = [Int](repeating: 0, count: width * height), sizes = [0]
        for start in 0..<width * height where rgba[start * 4 + 3] != 0 && label[start] == 0 {
            sizes.append(0)
            var stack = [start]
            label[start] = sizes.count - 1
            while let i = stack.popLast() {
                sizes[label[start]] += 1
                for n in neighbors(i) where rgba[n * 4 + 3] != 0 && label[n] == 0 {
                    label[n] = label[start]
                    stack.append(n)
                }
            }
        }
        let main = sizes.max() ?? 0
        for i in 0..<width * height where label[i] != 0 && sizes[label[i]] < main / 50 {
            rgba[i * 4 + 3] = 0
        }
    }

    /// What's seen of it.
    var bounds: CGRect {
        var x0 = width, y0 = height, x1 = -1, y1 = -1
        for i in 0..<width * height where rgba[i * 4 + 3] > 8 {
            (x0, x1) = (min(x0, i % width), max(x1, i % width))
            (y0, y1) = (min(y0, i / width), max(y1, i / width))
        }
        return x1 < 0 ? .zero : CGRect(x: x0, y: y0, width: x1 - x0 + 1, height: y1 - y0 + 1)
    }

    /// Gives empty pixels the color of the nearest one that isn't.
    mutating func bleed() {
        var known = (0..<width * height).map { rgba[$0 * 4 + 3] != 0 }
        var edge = known.indices.filter { known[$0] }
        while !edge.isEmpty {
            var next: [Int] = []
            for i in edge {
                for n in neighbors(i) where !known[n] {
                    known[n] = true
                    for c in 0..<3 { rgba[n * 4 + c] = rgba[i * 4 + c] }
                    next.append(n)
                }
            }
            edge = next
        }
    }
}

let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
    .deletingLastPathComponent().appendingPathComponent("content/hud")
let names = CommandLine.arguments.count > 1 ? Array(CommandLine.arguments.dropFirst()) : pictures.keys.sorted()
for name in names {
    guard let clean = pictures[name] else { fail("no picture is called \(name): \(pictures.keys.sorted())") }
    let from = root.appendingPathComponent("src/\(name).png")
    guard let source = CGImageSourceCreateWithURL(from as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { fail("can't read \(from.path)") }
    var picture = Picture(image, width: image.width, height: image.height)
    if clean.fringe > 0 { picture.peel(clean) }
    let bounds = picture.bounds
    guard bounds.width > 0, let cut = picture.image(premultiplied: true).cropping(to: bounds) else {
        fail("\(name): nothing is left of it")
    }
    let scale = min(1, Double(clean.largest) / Double(max(cut.width, cut.height)))
    var small = Picture(cut, width: Int((Double(cut.width) * scale).rounded()),
                        height: Int((Double(cut.height) * scale).rounded()))
    small.bleed()
    let to = root.appendingPathComponent("\(name).png")
    guard let file = CGImageDestinationCreateWithURL(to as CFURL, UTType.png.identifier as CFString, 1, nil) else {
        fail("can't write \(to.path)")
    }
    CGImageDestinationAddImage(file, small.image(premultiplied: false), nil)
    guard CGImageDestinationFinalize(file) else { fail("can't write \(to.path)") }
    print("\(name): \(small.width) x \(small.height)")
}
