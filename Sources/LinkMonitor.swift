import AppKit
import ApplicationServices

final class LinkMonitor {
    private var tap: CFMachPort?
    private var source: CFRunLoopSource?
    private var appActivationObserver: NSObjectProtocol?
    private var preparedChrome: NSRunningApplication?
    private var interceptedClick: (button: Int64, url: URL)?
    private let systemAccessibility = AXUIElementCreateSystemWide()
    private let showChooser: (URL, NSPoint) -> Void

    init(showChooser: @escaping (URL, NSPoint) -> Void) {
        self.showChooser = showChooser
        AXUIElementSetMessagingTimeout(systemAccessibility, 0.08)
    }

    var isRunning: Bool {
        guard let tap else { return false }
        return CGEvent.tapIsEnabled(tap: tap)
    }

    func start() {
        guard AXIsProcessTrusted() else { return }
        if let tap {
            CGEvent.tapEnable(tap: tap, enable: true)
            return
        }

        let types: [CGEventType] = [.leftMouseDown, .leftMouseUp, .leftMouseDragged,
                                    .rightMouseDown, .rightMouseUp, .rightMouseDragged]
        let mask = types.reduce(CGEventMask(0)) { $0 | (1 << $1.rawValue) }
        guard let tap = CGEvent.tapCreate(
            tap: .cgSessionEventTap, place: .headInsertEventTap, options: .defaultTap,
            eventsOfInterest: mask, callback: { _, type, event, info in
                guard let info else { return Unmanaged.passUnretained(event) }
                return Unmanaged<LinkMonitor>.fromOpaque(info).takeUnretainedValue()
                    .handle(type, event: event)
            }, userInfo: Unmanaged.passUnretained(self).toOpaque()
        ) else { return }

        self.tap = tap
        let source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0)
        self.source = source
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        let workspace = NSWorkspace.shared
        appActivationObserver = workspace.notificationCenter.addObserver(
            forName: NSWorkspace.didActivateApplicationNotification, object: nil, queue: .main
        ) { [weak self] notification in
            if let app = notification.userInfo?[NSWorkspace.applicationUserInfoKey] as? NSRunningApplication {
                self?.prepareChrome(app)
            }
        }
        if let chrome = NSRunningApplication.runningApplications(withBundleIdentifier: "com.google.Chrome").first {
            prepareChrome(chrome)
        }
    }

    deinit {
        if let appActivationObserver { NSWorkspace.shared.notificationCenter.removeObserver(appActivationObserver) }
        if let source { CFRunLoopRemoveSource(CFRunLoopGetMain(), source, .commonModes) }
        if let tap { CFMachPortInvalidate(tap) }
    }

    private func prepareChrome(_ app: NSRunningApplication) {
        guard app.bundleIdentifier == "com.google.Chrome", app != preparedChrome,
              !app.isTerminated, AXIsProcessTrusted()
        else { return }

        let element = AXUIElementCreateApplication(app.processIdentifier)
        // Chrome enables its webpage accessibility tree in response to this request.
        // Request it before a click, because Chrome processes it asynchronously.
        let result = AXUIElementSetAttributeValue(element, "AXEnhancedUserInterface" as CFString, kCFBooleanTrue)
        if result == .success || result == .attributeUnsupported {
            // Chrome handles the request before passing the setter on to AppKit.
            preparedChrome = app
        }
    }

    private func handle(_ type: CGEventType, event: CGEvent) -> Unmanaged<CGEvent>? {
        let unchanged = Unmanaged.passUnretained(event)
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            interceptedClick = nil
            if let tap { CGEvent.tapEnable(tap: tap, enable: true) }
            return unchanged
        }

        let button = event.getIntegerValueField(.mouseEventButtonNumber)
        switch type {
        case .leftMouseDown, .rightMouseDown:
            guard interceptedClick == nil, event.flags.contains(.maskControl),
                  let url = link(at: event.location)
            else { return unchanged }
            interceptedClick = (button, url)
            return nil
        case .leftMouseDragged, .rightMouseDragged:
            return interceptedClick?.button == button ? nil : unchanged
        case .leftMouseUp, .rightMouseUp:
            guard let click = interceptedClick, click.button == button else { return unchanged }
            interceptedClick = nil
            let point = NSEvent.mouseLocation
            DispatchQueue.main.async { [showChooser] in showChooser(click.url, point) }
            return nil
        default:
            return unchanged
        }
    }

    private func link(at point: CGPoint) -> URL? {
        var hit: AXUIElement?
        guard AXUIElementCopyElementAtPosition(systemAccessibility, Float(point.x), Float(point.y), &hit) == .success
        else { return nil }
        var element = hit
        let deadline = ProcessInfo.processInfo.systemUptime + 0.12
        for _ in 0..<12 {
            guard let current = element, ProcessInfo.processInfo.systemUptime < deadline,
                  let role = attribute(kAXRoleAttribute, of: current) as? String
            else { return nil }
            if role == NSAccessibility.Role.link.rawValue {
                let value = attribute(kAXURLAttribute, of: current)
                if let url = value as? URL { return webURL(url.absoluteString) }
                if let text = value as? String { return webURL(text) }
                return nil
            }
            if role == "AXWebArea" || role == kAXWindowRole || role == kAXApplicationRole { return nil }
            guard let parent = attribute(kAXParentAttribute, of: current),
                  CFGetTypeID(parent) == AXUIElementGetTypeID()
            else { return nil }
            element = (parent as! AXUIElement)
        }
        return nil
    }

    private func attribute(_ name: String, of element: AXUIElement) -> CFTypeRef? {
        var value: CFTypeRef?
        guard AXUIElementCopyAttributeValue(element, name as CFString, &value) == .success else { return nil }
        return value
    }
}
