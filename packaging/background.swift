// [INPUT]: 读取输出目录。使用 AppKit 字体和矢量路径。
// [OUTPUT]: 生成 1x、2x 的 Finder 背景图。
// [POS]: 只绘制引导。Finder 负责两个真实的拖放对象。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import AppKit

let width = 680, height = 424
typealias P = CGPoint
typealias R = CGRect
func rgb(_ value: Int, _ alpha: CGFloat = 1) -> NSColor {
    NSColor(srgbRed: CGFloat(value >> 16)/255, green: CGFloat(value >> 8 & 255)/255,
            blue: CGFloat(value & 255)/255, alpha: alpha)
}
let ink = rgb(0x111111), graphite = rgb(0x171717)
func gradient(_ colors: [NSColor], from a: P, to b: P) {
    NSGradient(colors: colors)!.draw(from: a, to: b, options: [.drawsBeforeStartingLocation, .drawsAfterEndingLocation])
}
func stroke(_ path: NSBezierPath, color: NSColor, thickness: CGFloat) {
    color.setStroke()
    path.lineWidth = thickness
    path.lineCapStyle = .round
    path.lineJoinStyle = .round
    path.stroke()
}
func text(_ s: String, y: CGFloat, size: CGFloat, weight: NSFont.Weight, color: NSColor) {
    let attributes: [NSAttributedString.Key: Any] = [.font: NSFont.systemFont(ofSize: size, weight: weight),
                                                   .foregroundColor: color]
    let label = NSString(string: s)
    let dims = label.size(withAttributes: attributes)
    label.draw(at: P(x: ((680-dims.width)/2).rounded(), y: (y-dims.height/2).rounded()), withAttributes: attributes)
}
func face(_ points: [P], _ colors: [NSColor]) {
    NSGraphicsContext.saveGraphicsState()
    let p = NSBezierPath()
    p.move(to: points[0])
    for point in points.dropFirst() { p.line(to: point) }
    p.close()
    p.addClip()
    gradient(colors, from: points[0], to: points[1])
    NSGraphicsContext.restoreGraphicsState()
}
func shadow(_ blur: CGFloat, _ y: CGFloat, alpha: CGFloat = 0.14, _ body: ()->Void) {
    NSGraphicsContext.saveGraphicsState()
    let shadow = NSShadow()
    shadow.shadowColor = rgb(0x141414,alpha)
    shadow.shadowOffset = NSSize(width:0,height:-y)
    shadow.shadowBlurRadius = blur
    shadow.set()
    body()
    NSGraphicsContext.restoreGraphicsState()
}
func paper(_ p: NSBezierPath, _ a:Int, _ b:Int) {
    shadow(10, -3, alpha:0.10) { rgb(a).setFill(); p.fill() }
    NSGraphicsContext.saveGraphicsState()
    p.addClip()
    gradient([rgb(a),rgb(b)],from:P(x:p.bounds.midX,y:p.bounds.minY),to:P(x:p.bounds.midX,y:p.bounds.maxY))
    stroke(p,color:rgb(0xffffff,0.95),thickness:2)
    NSGraphicsContext.restoreGraphicsState()
}
func cloudBank(_ y: CGFloat, _ mirror: Bool, _ first: Int, _ last: Int) {
    NSGraphicsContext.saveGraphicsState()
    if mirror { NSAffineTransform(transform: AffineTransform(m11:-1,m12:0,m21:0,m22:1,tX:680,tY:0)).concat() }
    let p = NSBezierPath()
    NSAffineTransform(transform: AffineTransform(translationByX: -68, byY: -8)).concat()
    p.move(to:P(x:-15,y:y))
    p.curve(to:P(x:66,y:y+39),controlPoint1:P(x:24,y:y-9),controlPoint2:P(x:49,y:y+9))
    p.curve(to:P(x:152,y:y+72),controlPoint1:P(x:87,y:y+20),controlPoint2:P(x:141,y:y+38))
    p.curve(to:P(x:245,y:y+143),controlPoint1:P(x:193,y:y+65),controlPoint2:P(x:236,y:y+94))
    p.line(to:P(x:245,y:530)); p.line(to:P(x:-15,y:530)); p.close()
    paper(p, first, last)
    NSGraphicsContext.restoreGraphicsState()
}
func ellipse(_ x: CGFloat,_ y: CGFloat,_ radius: CGFloat, _ color: NSColor) {
    color.setFill()
    NSBezierPath(ovalIn:R(x:x-radius,y:y-radius,width:2*radius,height:2*radius)).fill()
}
func sky() {
    gradient([rgb(0xeeeeee),rgb(0xfbfbfb),rgb(0xfefefe),rgb(0xeeeeee)],
             from:P(x:340,y:-60),to:P(x:340,y:415))
    // ==== 渐隐点阵与版画日出 ====
    for y in stride(from: 6, through: 417, by: 12) {
        for x in stride(from: 4, through: 677, by: 12) {
            let a = abs(Double(x-340))/340
            ellipse(CGFloat(x),CGFloat(y),0.75,rgb(0x111111,0.15*a*a))
        }
    }
    // ==== 三层模切云 ====
    shadow(18, 4, alpha:0.11) { ellipse(606,64,35,rgb(0x212121)) }
    NSGraphicsContext.saveGraphicsState()
    let sun = NSBezierPath(ovalIn:R(x:571,y:29,width:70,height:70))
    sun.addClip()
    gradient([rgb(0x0a0a0a),rgb(0x333333)],from:P(x:606,y:29),to:P(x:606,y:99))
    for i in 0...8 {
        rgb(0xffffff,0.9).setFill()
        NSBezierPath(rect:R(x:568,y:48+CGFloat(i)*4,width:80,height:0.5+CGFloat(i)*0.32)).fill()
    }
    NSGraphicsContext.restoreGraphicsState()
    for i in 0...6 {
        let a = CGFloat(i)*0.39-2.65
        let p = NSBezierPath()
        p.move(to:P(x:606+44*cos(a), y:64+44*sin(a)))
        p.line(to:P(x:606+51*cos(a), y:64+51*sin(a)))
        stroke(p,color:rgb(0x171717),thickness:3)
    }
    let p = NSBezierPath()
    p.move(to:P(x:510,y:101))
    p.curve(to:P(x:562,y:80), controlPoint1:P(x:516,y:81),controlPoint2:P(x:540,y:71))
    p.curve(to:P(x:625,y:61), controlPoint1:P(x:573,y:56),controlPoint2:P(x:599,y:52))
    p.curve(to:P(x:705,y:14), controlPoint1:P(x:642,y:24),controlPoint2:P(x:663,y:11))
    p.line(to:P(x:705,y:101));p.close()
    paper(p,0xffffff,0xededed)
    let q = NSBezierPath()
    q.move(to:P(x:-20,y:85))
    q.curve(to:P(x:57,y:43),controlPoint1:P(x:-24,y:40),controlPoint2:P(x:24,y:11))
    q.curve(to:P(x:113,y:61),controlPoint1:P(x:76,y:34),controlPoint2:P(x:97,y:36))
    q.curve(to:P(x:157,y:85),controlPoint1:P(x:134,y:57),controlPoint2:P(x:151,y:69))
    q.close()
    paper(q,0xffffff,0xf3f3f3)
    for i in 0..<3 {
        let z = CGFloat(i)*16
        let b = NSBezierPath()
        b.move(to:P(x:163+z*1.17,y:111-z*1.25))
        b.curve(to:P(x:185+z*1.17,y:105-z*1.25),controlPoint1:P(x:168+z*1.17,y:106-z*1.25),controlPoint2:P(x:173+z*1.17,y:112-z*1.25))
        stroke(b,color:rgb(0x141414,0.32),thickness:1.8)
    }
    cloudBank(266,false,0xfafafa,0xc2c2c2)
    cloudBank(248,true,0xfafafa,0xc2c2c2)
    cloudBank(310,false,0xffffff,0xdddddd)
    cloudBank(307,true,0xffffff,0xdddddd)
    cloudBank(365,false,0xffffff,0xf4f4f4)
    cloudBank(350,true,0xffffff,0xf4f4f4)
}
func wordmark() {
    // ==== 两个 o 看向右侧的目标 ====
    shadow(4, 3, alpha:0.18) {
        text("Voco", y:62,size:55,weight:.black,color:rgb(0xbcbcbc))
        text("Voco", y:61,size:55,weight:.black,color:rgb(0xe7e7e7))
        text("Voco", y:60,size:55,weight:.black,color:rgb(0xffffff))
    }
    shadow(1,1,alpha:0.08) {
        text("Voco", y:59,size:55,weight:.black,color:ink)
    }
    for x in [324.0,391.0] {
        ellipse(x,65,10.6,.white)
        ellipse(x+3.8,67.0,5.7,ink)
        ellipse(x+5.0,64.6,1.5,.white)
    }
}
func draw() {
    sky()
    wordmark()
    text("将 Voco 拖入右侧文件夹", y:124, size:21, weight:.semibold, color:ink)
    text("拷贝完成后，从「应用程序」打开 Voco", y:356, size:16, weight:.medium, color:rgb(0x454545))
    // ==== 波形聚成向右的纸飞机 ====
    let levels: [CGFloat] = [2,5,4,9,16,7,14,26,35,20,8,14,24,17,8,12,7,4,3,2,1]
    for (i,h) in levels.enumerated() {
        let x = 215.0 + CGFloat(i)*7.5
        let cy = 225 + 10*sin(Double(i)/4 + 0.25)
        let p = NSBezierPath()
        p.move(to: P(x:x,y:cy-h))
        p.line(to: P(x:x,y:cy+h))
        stroke(p,color:rgb(0x101010,0.16 + 0.84*CGFloat(i)/20),thickness:4.4)
    }
    let tip = P(x:466,y:200), back = P(x:357,y:188), center = P(x:386,y:217)
    let lower = P(x:384,y:258), wing = P(x:410,y:241), fold = P(x:397,y:227)
    let shadow = NSShadow()
    NSGraphicsContext.saveGraphicsState()
    shadow.shadowBlurRadius = 8
    shadow.shadowColor = rgb(0x0a0a0a,0.21)
    shadow.shadowOffset = NSSize(width:0,height:-7)
    shadow.set()
    face([back,tip,wing,lower,center],[graphite,graphite])
    NSGraphicsContext.restoreGraphicsState()
    face([back,tip,center],[rgb(0x999999),rgb(0x414141),rgb(0x080808)])
    face([lower,center,tip],[rgb(0x030303),rgb(0x363636)])
    face([lower,fold,tip],[rgb(0xbcbcbc),rgb(0xfefefe)])
    face([lower,wing,tip],[rgb(0x070707),rgb(0x363636)])
    face([wing,tip,fold],[rgb(0x0d0d0d),rgb(0x454545),rgb(0x858585)])
    let crease = NSBezierPath()
    crease.move(to:back); crease.line(to:tip); crease.line(to:fold)
    stroke(crease,color:rgb(0xffffff,0.72),thickness:1.1)
    for i in 0..<3 {
        let angle = CGFloat(i-1)*0.34-0.81
        let p = NSBezierPath()
        p.move(to:P(x: 561 + 64*cos(angle), y:219+58*sin(angle)))
        p.line(to:P(x: 561 + 75*cos(angle), y:219+69*sin(angle)))
        stroke(p,color:graphite,thickness:3.3)
    }
}
for scale in [1,2] {
    let rep = NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:width*scale,pixelsHigh:height*scale,bitsPerSample:8,samplesPerPixel:4,hasAlpha:true,isPlanar:false,colorSpaceName:.deviceRGB,bytesPerRow:0,bitsPerPixel:0)!
    rep.size = NSSize(width:width,height:height)
    let context = NSGraphicsContext(bitmapImageRep:rep)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(cgContext:context.cgContext,flipped:true)
    context.cgContext.translateBy(x:0,y:CGFloat(height))
    context.cgContext.scaleBy(x:1,y:-1)
    draw()
    NSGraphicsContext.restoreGraphicsState()
    let name = scale == 1 ? "sky.png" : "sky@2x.png"
    // ==== 极细的纸纹。两个倍率使用确定的噪点序列 ====
    var seed: UInt32 = 92
    let bytes = rep.bitmapData!
    for row in 0..<rep.pixelsHigh {
        for col in 0..<rep.pixelsWide {
            seed = seed &* 1664525 &+ 1013904223
            let d = Int(seed >> 28) / 2 - 4
            let offset = row * rep.bytesPerRow + col * 4
            for k in 0...2 { bytes[offset+k] = UInt8(clamping:Int(bytes[offset+k])+d) }
        }
    }
    try rep.representation(using:.png,properties:[:])!.write(to:URL(fileURLWithPath:CommandLine.arguments[1]).appendingPathComponent(name))
}
