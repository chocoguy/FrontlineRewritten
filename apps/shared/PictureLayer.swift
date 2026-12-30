import QuartzCore

extension CAMetalLayer {
    /// How the layer takes the game's picture: its colors are sRGB's, which the system
    /// fits to the screen's own. (Sent as they are, they look too strong on a screen
    /// wider than sRGB, as iPhones' and iPads' are, and far too strong on one in HDR
    /// mode, whose red, green and blue are BT.2020's.) In HDR 1 is white and what's
    /// over it is brighter: the game fits that to the screen itself (display.mm), so
    /// the system leaves it alone.
    func takePicture(hdr: Bool) {
        pixelFormat = hdr ? .rgba16Float : .bgra8Unorm
        colorspace = CGColorSpace(name: hdr ? CGColorSpace.extendedSRGB : CGColorSpace.sRGB)
        #if !os(tvOS)  // (which has only the newer way to ask)
        wantsExtendedDynamicRangeContent = hdr
        #endif
        preferredDynamicRange = hdr ? .high : .standard
        toneMapMode = hdr ? .never : .automatic
    }
}
