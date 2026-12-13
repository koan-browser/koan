import Foundation
import Cocoa
import ApplicationServices
import CoreGraphics

func axCopy(_ el: AXUIElement, _ attr: String) -> CFTypeRef? {
    var ref: CFTypeRef?
    let err = AXUIElementCopyAttributeValue(el, attr as CFString, &ref)
    return err == .success ? ref : nil
}

func axString(_ el: AXUIElement, _ attr: String) -> String? {
    return axCopy(el, attr) as? String
}

func axBool(_ el: AXUIElement, _ attr: String) -> Bool? {
    if let b = axCopy(el, attr) as? Bool { return b }
    if let n = axCopy(el, attr) as? NSNumber { return n.boolValue }
    return nil
}

func axRect(_ el: AXUIElement) -> CGRect? {
    guard let posRef = axCopy(el, kAXPositionAttribute),
          let sizeRef = axCopy(el, kAXSizeAttribute) else {
        return nil
    }
    var pt = CGPoint.zero
    var sz = CGSize.zero
    let okPos = AXValueGetValue(posRef as! AXValue, .cgPoint, &pt)
    let okSz = AXValueGetValue(sizeRef as! AXValue, .cgSize, &sz)
    guard okPos && okSz else { return nil }
    return CGRect(origin: pt, size: sz)
}

func pickCGWindowId(pid: pid_t) -> Int? {
    for opts: CGWindowListOption in [[.optionOnScreenOnly, .excludeDesktopElements], [.optionAll, .excludeDesktopElements]] {
        guard let list = CGWindowListCopyWindowInfo(opts, kCGNullWindowID) as? [[String: Any]] else {
            continue
        }
        var bestId: Int?
        var bestArea: Double = -1
        for info in list {
            guard let owner = info[kCGWindowOwnerPID as String] as? Int, owner == Int(pid),
                  let layer = info[kCGWindowLayer as String] as? Int, layer == 0,
                  let wid = info[kCGWindowNumber as String] as? Int else {
                continue
            }
            let bounds = info[kCGWindowBounds as String] as? [String: Any]
            let w = (bounds?["Width"] as? Double) ?? 0
            let h = (bounds?["Height"] as? Double) ?? 0
            let area = w * h
            if area > bestArea {
                bestArea = area
                bestId = wid
            }
        }
        if bestId != nil {
            return bestId
        }
    }
    return nil
}

func pickPrimaryWindow(_ app: AXUIElement) -> AXUIElement? {
    guard let wins = axCopy(app, kAXWindowsAttribute) as? [AXUIElement], !wins.isEmpty else {
        return nil
    }
    var best = wins[0]
    var bestScore = -1.0
    for w in wins {
        let r = axRect(w) ?? .zero
        let isMain = (axBool(w, kAXMainAttribute) == true) ? 1_000_000_000.0 : 0.0
        let score = isMain + Double(r.width * r.height)
        if score > bestScore {
            bestScore = score
            best = w
        }
    }
    return best
}

let wantedSubroles: Set<String> = [
    "AXCloseButton",
    "AXMinimizeButton",
    "AXFullScreenButton",
    "AXZoomButton",
]

func collectButtons(_ win: AXUIElement) -> [(subrole: String, el: AXUIElement, rect: CGRect)] {
    var out: [(String, AXUIElement, CGRect)] = []
    var seenKeys: Set<String> = []

    func addIfMatch(_ el: AXUIElement, fallbackSubrole: String? = nil) {
        let sub = axString(el, kAXSubroleAttribute) ?? fallbackSubrole ?? ""
        guard wantedSubroles.contains(sub), let r = axRect(el), r.width > 0, r.height > 0 else {
            return
        }
        let key = "\(sub)|\(Int(round(r.origin.x)))|\(Int(round(r.origin.y)))"
        if !seenKeys.contains(key) {
            seenKeys.insert(key)
            out.append((sub, el, r))
        }
    }

    for attr in [kAXCloseButtonAttribute, kAXMinimizeButtonAttribute, kAXFullScreenButtonAttribute, kAXZoomButtonAttribute] {
        if let btnRef = axCopy(win, attr) {
            let btn = btnRef as! AXUIElement
            addIfMatch(btn)
        }
    }

    var queue: [(AXUIElement, Int)] = [(win, 0)]
    var visited = 0
    while !queue.isEmpty && visited < 400 {
        let (node, depth) = queue.removeFirst()
        visited += 1
        addIfMatch(node)
        if depth >= 8 { continue }
        if let children = axCopy(node, kAXChildrenAttribute) as? [AXUIElement] {
            for c in children {
                queue.append((c, depth + 1))
            }
        }
    }

    return out
}

func emitJson(_ obj: Any) {
    let data = try! JSONSerialization.data(withJSONObject: obj, options: [.prettyPrinted, .sortedKeys])
    FileHandle.standardOutput.write(data)
    FileHandle.standardOutput.write("\n".data(using: .utf8)!)
}

func fail(_ msg: String) -> Never {
    FileHandle.standardError.write("\(msg)\n".data(using: .utf8)!)
    exit(1)
}

let args = CommandLine.arguments
guard args.count >= 3, let pidNum = Int32(args[2]) else {
    fail("Usage: mac-ax-probe <inspect|press-green> <pid>")
}
let cmd = args[1]
let pid = pid_t(pidNum)
let app = AXUIElementCreateApplication(pid)

if cmd == "inspect" {
    guard let win = pickPrimaryWindow(app) else {
        fail("No AX window found for pid \(pid)")
    }
    let frame = axRect(win) ?? .zero
    let fullscreen = axBool(win, "AXFullScreen") ?? false
    let wid = pickCGWindowId(pid: pid)
    let buttons = collectButtons(win).map { item -> [String: Any] in
        let r = item.rect
        return [
            "subrole": item.subrole,
            "x": r.origin.x,
            "y": r.origin.y,
            "w": r.size.width,
            "h": r.size.height,
            "relX": r.origin.x - frame.origin.x,
            "relCy": (r.origin.y + r.size.height / 2.0) - frame.origin.y,
        ]
    }
    emitJson([
        "pid": Int(pid),
        "windowId": wid.map { $0 as Any } ?? NSNull(),
        "fullscreen": fullscreen,
        "frame": [
            "x": frame.origin.x,
            "y": frame.origin.y,
            "w": frame.size.width,
            "h": frame.size.height,
        ],
        "buttons": buttons,
    ])
} else if cmd == "press-green" {
    if let running = NSRunningApplication(processIdentifier: pid) {
        running.activate(options: [.activateAllWindows, .activateIgnoringOtherApps])
        Thread.sleep(forTimeInterval: 0.25)
    }
    guard let win = pickPrimaryWindow(app) else {
        fail("No AX window found for pid \(pid)")
    }
    let fsBefore = axBool(win, "AXFullScreen") ?? false
    let buttons = collectButtons(win)
    guard let target = buttons.first(where: { $0.subrole == "AXFullScreenButton" })
            ?? buttons.first(where: { $0.subrole == "AXZoomButton" }) else {
        fail("No green button (AXFullScreenButton/AXZoomButton) found for pid \(pid)")
    }
    let err = AXUIElementPerformAction(target.el, kAXPressAction as CFString)
    emitJson([
        "pid": Int(pid),
        "pressed": err == .success,
        "error": Int(err.rawValue),
        "subrole": target.subrole,
        "fullscreenBefore": fsBefore,
    ])
    if err != .success {
        exit(1)
    }
} else {
    fail("Unknown command '\(cmd)'. Expected inspect or press-green.")
}
