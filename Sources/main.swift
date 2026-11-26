import AppKit
import ApplicationServices

final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate {
    // macOS uses HTTP to initiate the default-browser confirmation.
    private static let webSchemes = ["http", "https"]
    private static let lastBrowserChoiceKey = "lastBrowserChoice"
    private static let discardChoiceID = "discard"
    private let chooserIcon = NSImage(systemSymbolName: "arrow.up.right.square", accessibilityDescription: "Choose Browser")
    private let statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
    private let statusMenu = NSMenu()
    private let permissionItem = NSMenuItem()
    private let defaultBrowserStatus = NSTextField(labelWithString: "")
    private let defaultBrowserButton = NSButton(title: "Make Default Browser…", target: nil, action: nil)
    private let setupStatus = NSTextField(labelWithString: "")
    private let setupEnableButton = NSButton(title: "Enable Ctrl-Click…", target: nil, action: nil)
    private var setupWindow: NSWindow?
    private var changingDefaultBrowser = false
    private var permissionPoll: Timer?
    private var readyForLinks = false
    private var showingChooser = false
    private var pendingLinks: [(url: URL, point: NSPoint)] = []
    private lazy var monitor = LinkMonitor { [weak self] url, point in
        self?.showChooser(for: url, at: point)
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        if let button = statusItem.button {
            if let chooserIcon {
                button.image = chooserIcon
            } else {
                button.title = "CB"
            }
            button.toolTip = "Open Choose Browser"
            button.setAccessibilityLabel("Open Choose Browser")
            button.target = self
            button.action = #selector(statusItemClicked(_:))
            button.sendAction(on: [.leftMouseUp, .rightMouseUp])
        }

        statusMenu.delegate = self
        permissionItem.target = self
        statusMenu.addItem(permissionItem)
        statusMenu.addItem(.separator())
        addStatusItem("Open Choose Browser…", action: #selector(showSetup), image: chooserIcon)
        addStatusItem("Choose Browser for Copied Link…", action: #selector(chooseFromClipboard))
        statusMenu.addItem(.separator())
        addStatusItem("Quit Choose Browser", action: #selector(quit), key: "q")

        monitor.start()
        readyForLinks = true
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            if !self.pendingLinks.isEmpty {
                self.presentNextChooser()
            } else if !UserDefaults.standard.bool(forKey: "didShowSetup") {
                self.showSetup()
            }
        }
    }

    func application(_ application: NSApplication, open urls: [URL]) {
        let point = NSEvent.mouseLocation
        let links = urls.compactMap { webURL($0.absoluteString) }
        pendingLinks.append(contentsOf: links.map { ($0, point) })
        // Return from the system's open event before starting menu tracking.
        DispatchQueue.main.async { [weak self] in self?.presentNextChooser() }
    }

    @objc private func statusItemClicked(_ button: NSStatusBarButton) {
        if NSApp.currentEvent?.type == .rightMouseUp {
            let bottom = button.isFlipped ? button.bounds.maxY : button.bounds.minY
            statusMenu.popUp(positioning: nil, at: NSPoint(x: button.bounds.minX, y: bottom), in: button)
        } else {
            showSetup()
        }
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows: Bool) -> Bool {
        showSetup()
        return false
    }

    func applicationDidBecomeActive(_ notification: Notification) {
        monitor.start()
        updateSetupStatus()
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        monitor.start()
        if monitor.isRunning {
            permissionItem.title = "Ctrl-click a link to choose its browser"
            permissionItem.action = nil
        } else if AXIsProcessTrusted() {
            permissionItem.title = "Retry Ctrl-Click Setup"
            permissionItem.action = #selector(enableControlClick)
        } else {
            permissionItem.title = "Enable Ctrl-Click…"
            permissionItem.action = #selector(enableControlClick)
        }
    }

    @objc private func showSetup() {
        if setupWindow == nil {
            let window = NSWindow(
                contentRect: NSRect(x: 0, y: 0, width: 390, height: 296),
                styleMask: [.titled, .closable, .fullSizeContentView], backing: .buffered, defer: false
            )
            window.title = "Choose Browser"
            window.isReleasedWhenClosed = false

            defaultBrowserStatus.textColor = .secondaryLabelColor
            defaultBrowserButton.target = self
            defaultBrowserButton.action = #selector(makeDefaultBrowser)
            let instructions = NSTextField(wrappingLabelWithString:
                "Hold Control and left-click a web link to choose a Chrome profile or Firefox.")
            instructions.preferredMaxLayoutWidth = 346
            setupStatus.textColor = .secondaryLabelColor
            setupEnableButton.target = self
            setupEnableButton.action = #selector(enableControlClick)
            let clipboardButton = NSButton(
                title: "Choose Browser for Copied Link…", target: self, action: #selector(chooseFromClipboard)
            )
            let quitButton = NSButton(title: "Quit Choose Browser", target: self, action: #selector(quit))
            let stack = NSStackView(views: [
                defaultBrowserStatus, defaultBrowserButton,
                instructions, setupStatus, setupEnableButton, clipboardButton, quitButton
            ])
            stack.orientation = .vertical
            stack.alignment = .leading
            stack.spacing = 10
            stack.setCustomSpacing(18, after: defaultBrowserButton)
            stack.setCustomSpacing(15, after: setupStatus)
            stack.translatesAutoresizingMaskIntoConstraints = false
            if let contentView = window.contentView,
               let contentGuide = window.contentLayoutGuide as? NSLayoutGuide {
                contentView.addSubview(stack)
                NSLayoutConstraint.activate([
                    stack.topAnchor.constraint(equalTo: contentGuide.topAnchor, constant: 22),
                    stack.leadingAnchor.constraint(equalTo: contentView.leadingAnchor, constant: 22),
                    stack.trailingAnchor.constraint(equalTo: contentView.trailingAnchor, constant: -22)
                ])
                addSetupTitle(to: window, in: contentView, above: contentGuide)
            }
            window.center()
            setupWindow = window
        }
        monitor.start()
        updateSetupStatus()
        setupWindow?.makeKeyAndOrderFront(nil)
        activate()
        UserDefaults.standard.set(true, forKey: "didShowSetup")
    }

    private func addSetupTitle(to window: NSWindow, in contentView: NSView, above contentGuide: NSLayoutGuide) {
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true

        let titleArea = NSLayoutGuide()
        contentView.addLayoutGuide(titleArea)
        let icon = NSImageView()
        icon.image = chooserIcon
        icon.imageScaling = .scaleProportionallyDown
        let title = NSTextField(labelWithString: window.title)
        title.font = .systemFont(ofSize: NSFont.systemFontSize, weight: .semibold)
        let titleRow = NSStackView(views: [icon, title])
        titleRow.orientation = .horizontal
        titleRow.alignment = .centerY
        titleRow.spacing = 6
        titleRow.translatesAutoresizingMaskIntoConstraints = false
        contentView.addSubview(titleRow)
        NSLayoutConstraint.activate([
            titleArea.topAnchor.constraint(equalTo: contentView.topAnchor),
            titleArea.bottomAnchor.constraint(equalTo: contentGuide.topAnchor),
            titleArea.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
            titleArea.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),
            titleRow.centerXAnchor.constraint(equalTo: titleArea.centerXAnchor),
            titleRow.centerYAnchor.constraint(equalTo: titleArea.centerYAnchor),
            icon.widthAnchor.constraint(equalToConstant: 16),
            icon.heightAnchor.constraint(equalToConstant: 16)
        ])
    }

    private func updateSetupStatus() {
        guard setupWindow != nil else { return }
        let isDefaultBrowser = Self.webSchemes.allSatisfy(isDefaultHandler(for:))
        if changingDefaultBrowser {
            defaultBrowserStatus.stringValue = "Waiting for macOS…"
        } else {
            defaultBrowserStatus.stringValue = isDefaultBrowser
                ? "Choose Browser is your default browser."
                : "Show the picker for links from Slack and other apps."
        }
        defaultBrowserButton.isEnabled = !isDefaultBrowser && !changingDefaultBrowser

        let trusted = AXIsProcessTrusted()
        let running = monitor.isRunning
        setupStatus.stringValue = running
            ? "Ctrl-click is enabled."
            : trusted ? "Ctrl-click is currently unavailable." : "Ctrl-click requires Accessibility access."
        setupEnableButton.title = trusted && !running ? "Retry Ctrl-Click Setup" : "Enable Ctrl-Click…"
        setupEnableButton.isEnabled = !running
    }

    private func isDefaultHandler(for scheme: String) -> Bool {
        guard let url = URL(string: "\(scheme)://example.com"),
              let application = NSWorkspace.shared.urlForApplication(toOpen: url)
        else { return false }
        return application.resolvingSymlinksInPath() == Bundle.main.bundleURL.resolvingSymlinksInPath()
    }

    @objc private func makeDefaultBrowser() {
        guard !changingDefaultBrowser else { return }
        changingDefaultBrowser = true
        updateSetupStatus()
        Task { @MainActor in
            defer {
                changingDefaultBrowser = false
                updateSetupStatus()
            }
            do {
                for scheme in Self.webSchemes where !isDefaultHandler(for: scheme) {
                    try await NSWorkspace.shared.setDefaultApplication(
                        at: Bundle.main.bundleURL, toOpenURLsWithScheme: scheme
                    )
                }
            } catch {
                showAlert(
                    "Couldn’t set the default browser",
                    detail: "You can select Choose Browser under System Settings → Desktop & Dock → Default web browser."
                )
            }
        }
    }

    private func addStatusItem(_ title: String, action: Selector, key: String = "", image: NSImage? = nil) {
        let item = NSMenuItem(title: title, action: action, keyEquivalent: key)
        item.target = self
        item.image = image
        statusMenu.addItem(item)
    }

    @objc private func enableControlClick() {
        let options = [kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String: true] as CFDictionary
        if AXIsProcessTrustedWithOptions(options) {
            monitor.start()
            updateSetupStatus()
            if !monitor.isRunning {
                showAlert("Ctrl-click could not be enabled", detail: "Quit and reopen Choose Browser after granting Accessibility access.")
            }
            return
        }
        permissionPoll?.invalidate()
        let expires = Date().addingTimeInterval(120)
        permissionPoll = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] timer in
            guard let self, Date() < expires else {
                timer.invalidate()
                return
            }
            self.monitor.start()
            self.updateSetupStatus()
            if self.monitor.isRunning { timer.invalidate() }
        }
    }

    @objc private func chooseFromClipboard() {
        let pasteboard = NSPasteboard.general
        let url = pasteboard.string(forType: .URL).flatMap(webURL)
            ?? pasteboard.string(forType: .string).flatMap(webURL)
        guard let url else {
            showAlert("Copy a web link first", detail: "Copy an HTTP or HTTPS link and try again.")
            return
        }
        // The status menu must finish tracking before showing the chooser.
        DispatchQueue.main.async { [weak self] in
            self?.showChooser(for: url, at: NSEvent.mouseLocation)
        }
    }

    private func showChooser(for url: URL, at point: NSPoint) {
        pendingLinks.append((url, point))
        presentNextChooser()
    }

    private func presentNextChooser() {
        guard readyForLinks, !showingChooser, !pendingLinks.isEmpty else { return }
        let (url, point) = pendingLinks.removeFirst()
        showingChooser = true
        defer {
            showingChooser = false
            if !pendingLinks.isEmpty {
                DispatchQueue.main.async { [weak self] in self?.presentNextChooser() }
            }
        }

        let destinations = BrowserDestination.installed()
        guard !destinations.isEmpty else {
            showAlert("No supported browser found", detail: "Install Google Chrome or Firefox to open this link.")
            return
        }
        let menu = makeChooser(for: url, destinations: destinations)
        menu.popUp(positioning: nil, at: point, in: nil)
    }

    private func makeChooser(for url: URL, destinations: [BrowserDestination]) -> NSMenu {
        let lastChoice = UserDefaults.standard.string(forKey: Self.lastBrowserChoiceKey)
        let remembersDiscard = lastChoice == Self.discardChoiceID
        var ordered = destinations
        if let index = ordered.firstIndex(where: { $0.selectionID == lastChoice }), index > 0 {
            let remembered = ordered.remove(at: index)
            ordered.insert(remembered, at: 0)
        }

        let menu = NSMenu()
        menu.autoenablesItems = false
        let heading = NSMenuItem(title: url.host ?? "Choose a browser", action: nil, keyEquivalent: "")
        heading.isEnabled = false
        heading.image = chooserIcon
        menu.addItem(heading)
        menu.addItem(.separator())
        let countsByTitle = Dictionary(grouping: ordered, by: \.title).mapValues(\.count)
        for (index, destination) in ordered.enumerated() {
            let choice = BrowserChoice(destination: destination, url: url)
            var title = destination.title
            if countsByTitle[title, default: 0] > 1,
               case let .chrome(_, profile?) = destination {
                title += " — \(profile.directory)"
            }
            let item = NSMenuItem(title: title, action: #selector(openChoice(_:)), keyEquivalent: "")
            item.target = self
            item.representedObject = choice
            if destination.selectionID == lastChoice { item.state = .on }
            let shortcut = index + (remembersDiscard ? 2 : 1)
            if shortcut <= 9 {
                item.keyEquivalent = String(shortcut)
                item.keyEquivalentModifierMask = []
            }
            let icon = NSWorkspace.shared.icon(forFile: destination.application.path)
            icon.size = NSSize(width: 16, height: 16)
            item.image = icon
            menu.addItem(item)
        }
        menu.addItem(.separator())
        let discard = NSMenuItem(
            title: "Discard", action: #selector(discardLink), keyEquivalent: remembersDiscard ? "1" : ""
        )
        discard.target = self
        discard.keyEquivalentModifierMask = []
        discard.state = remembersDiscard ? .on : .off
        menu.addItem(discard)
        return menu
    }

    @objc private func openChoice(_ sender: NSMenuItem) {
        guard let choice = sender.representedObject as? BrowserChoice else { return }
        UserDefaults.standard.set(choice.destination.selectionID, forKey: Self.lastBrowserChoiceKey)
        choice.destination.open(choice.url) { [weak self] detail in
            self?.showAlert("Couldn’t open the link", detail: detail)
        }
    }

    @objc private func discardLink() {
        UserDefaults.standard.set(Self.discardChoiceID, forKey: Self.lastBrowserChoiceKey)
    }

    private func showAlert(_ message: String, detail: String) {
        DispatchQueue.main.async {
            let alert = NSAlert()
            alert.messageText = message
            alert.informativeText = detail
            self.activate()
            alert.runModal()
        }
    }

    private func activate() {
        if #available(macOS 14, *) {
            NSApp.activate()
        } else {
            NSApp.activate(ignoringOtherApps: true)
        }
    }

    @objc private func quit() {
        NSApp.terminate(nil)
    }
}

private struct BrowserChoice {
    let destination: BrowserDestination
    let url: URL
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.run()
