import AppKit

struct ChromeProfile {
    let directory: String
    let name: String

    static func installed(in root: URL) -> [ChromeProfile] {
        let state = readJSON(at: root.appendingPathComponent("Local State"))
        let profileState = state?["profile"] as? [String: Any]
        let cache = profileState?["info_cache"] as? [String: [String: Any]] ?? [:]

        // Preferences also lets us find profiles while Local State is unavailable.
        let directories = (try? FileManager.default.contentsOfDirectory(
            at: root, includingPropertiesForKeys: [.isDirectoryKey], options: [.skipsHiddenFiles]
        )) ?? []
        let knownDirectories = Set(directories.filter {
            (try? $0.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true
        }.map(\.lastPathComponent))
        let standardDirectories = knownDirectories.filter {
            $0 == "Default" || $0.range(of: #"^Profile [0-9]+$"#, options: .regularExpression) != nil
        }
        return Set(cache.keys).union(standardDirectories).compactMap { directory -> ChromeProfile? in
            guard knownDirectories.contains(directory), directory != "System Profile",
                  directory != "Guest Profile", cache[directory]?["is_omitted_from_profile_list"] as? Bool != true
            else { return nil }

            let preferences = root.appendingPathComponent(directory).appendingPathComponent("Preferences")
            guard cache[directory] != nil || FileManager.default.fileExists(atPath: preferences.path)
            else { return nil }

            let savedName = cache[directory]?["name"] as? String
                ?? (readJSON(at: preferences)?["profile"] as? [String: Any])?["name"] as? String
            let name = savedName?.trimmingCharacters(in: .whitespacesAndNewlines)
            return ChromeProfile(directory: directory, name: name.flatMap { $0.isEmpty ? nil : $0 } ?? directory)
        }.sorted {
            let order = $0.name.localizedStandardCompare($1.name)
            return order == .orderedSame
                ? $0.directory.localizedStandardCompare($1.directory) == .orderedAscending
                : order == .orderedAscending
        }
    }

    private static func readJSON(at url: URL) -> [String: Any]? {
        guard let data = try? Data(contentsOf: url) else { return nil }
        return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
    }
}

enum BrowserDestination {
    case chrome(application: URL, profile: ChromeProfile?)
    case firefox(application: URL)

    static func installed() -> [BrowserDestination] {
        var destinations: [BrowserDestination] = []
        if let chrome = applicationURL(identifier: "com.google.Chrome", name: "Google Chrome") {
            let root = FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent("Library/Application Support/Google/Chrome", isDirectory: true)
            let profiles = ChromeProfile.installed(in: root)
            destinations += profiles.isEmpty
                ? [.chrome(application: chrome, profile: nil)]
                : profiles.map { .chrome(application: chrome, profile: $0) }
        }
        if let firefox = applicationURL(identifier: "org.mozilla.firefox", name: "Firefox") {
            destinations.append(.firefox(application: firefox))
        }
        return destinations
    }

    private static func applicationURL(identifier: String, name: String) -> URL? {
        if let registered = NSWorkspace.shared.urlForApplication(withBundleIdentifier: identifier) {
            return registered
        }
        let folders = [
            URL(fileURLWithPath: "/Applications", isDirectory: true),
            FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Applications", isDirectory: true)
        ]
        return folders.map { $0.appendingPathComponent("\(name).app") }
            .first { Bundle(url: $0)?.bundleIdentifier == identifier }
    }

    var application: URL {
        switch self {
        case let .chrome(application, _), let .firefox(application): return application
        }
    }

    var title: String {
        switch self {
        case let .chrome(_, profile?): return "\(profile.name) (Chrome)"
        case .chrome: return "Google Chrome"
        case .firefox: return "Firefox"
        }
    }

    var selectionID: String {
        switch self {
        case let .chrome(_, profile?): return "com.google.Chrome/\(profile.directory)"
        case .chrome: return "com.google.Chrome"
        case .firefox: return "org.mozilla.firefox"
        }
    }

    func open(_ url: URL, reportError: @escaping (String) -> Void) {
        if case let .chrome(application, profile?) = self {
            guard let executable = Bundle(url: application)?.executableURL else {
                reportError("The Google Chrome executable could not be found.")
                return
            }

            // Chrome forwards these arguments to its running browser process when needed.
            let process = Process()
            process.executableURL = executable
            process.arguments = ["--profile-directory=\(profile.directory)", "--", url.absoluteString]
            process.standardOutput = FileHandle.nullDevice
            process.standardError = FileHandle.nullDevice
            // When Chrome starts cold it stays running. Wait only for launch, not for exit.
            do {
                try process.run()
            } catch {
                reportError(error.localizedDescription)
            }
            return
        }

        NSWorkspace.shared.open([url], withApplicationAt: application, configuration: .init()) { _, error in
            if let error {
                DispatchQueue.main.async { reportError(error.localizedDescription) }
            }
        }
    }
}

func webURL(_ text: String) -> URL? {
    let value = text.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !value.unicodeScalars.contains(where: CharacterSet.controlCharacters.contains),
          let url = URL(string: value), let scheme = url.scheme?.lowercased(),
          scheme == "http" || scheme == "https", let host = url.host, !host.isEmpty
    else { return nil }
    return url
}
