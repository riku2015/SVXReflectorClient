import Foundation

struct IOSServerProfile: Codable, Equatable, Identifiable {
    var id: UUID
    var name: String
    var host: String
    var port: String
    var username: String
    var passwordBase64: String

    init(id: UUID = UUID(), name: String, host: String, port: String, username: String, password: String) {
        self.id = id
        self.name = name.trimmingCharacters(in: .whitespacesAndNewlines)
        self.host = host
        self.port = port
        self.username = Self.uppercaseUsername(username)
        self.passwordBase64 = Data(password.utf8).base64EncodedString()
    }

    var password: String {
        guard let data = Data(base64Encoded: passwordBase64), let value = String(data: data, encoding: .utf8) else { return "" }
        return value
    }

    var summary: IOSServerProfileSummary {
        IOSServerProfileSummary(name: name,
                                endpoint: IOSServerProfiles.endpointLabel(host: host, port: port),
                                username: username)
    }

    private static func uppercaseUsername(_ value: String) -> String {
        value.replacingOccurrences(of: "ä", with: "Ä")
            .replacingOccurrences(of: "ö", with: "Ö")
            .replacingOccurrences(of: "å", with: "Å")
            .uppercased()
    }
}

/// Identifiable summary row for a saved profile: name, host:port and username.
/// Kept at model level so the list row and picker are readable offline.
struct IOSServerProfileSummary: Equatable {
    let name: String
    let endpoint: String
    let username: String
}

struct IOSServerProfileBook: Codable, Equatable {
    var profiles: [IOSServerProfile] = []
    var activeProfileID: UUID?
}

struct IOSServerProfileEditorState: Equatable {
    private(set) var book: IOSServerProfileBook
    private(set) var selectedProfileID: UUID?
    var name: String
    var host: String
    var port: String
    var username: String
    var password: String

    private let baselineHost: String
    private let baselinePort: String
    private let baselineUsername: String
    private let baselinePassword: String

    init(book: IOSServerProfileBook,
         selectedProfileID: UUID?,
         serverHost: String,
         serverPort: String,
         serverUsername: String,
         password: String) {
        self.book = book
        baselineHost = serverHost
        baselinePort = serverPort
        baselineUsername = serverUsername
        baselinePassword = password
        if let selectedProfileID, let profile = book.profiles.first(where: { $0.id == selectedProfileID }) {
            self.selectedProfileID = profile.id
            name = profile.name
            host = profile.host
            port = profile.port
            username = profile.username
            self.password = profile.password
        } else {
            let hasLegacyEndpoint = !serverHost.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
            self.selectedProfileID = nil
            name = ""
            host = hasLegacyEndpoint ? serverHost : ""
            port = hasLegacyEndpoint ? serverPort : IOSServerProfiles.defaultNewProfilePort
            username = hasLegacyEndpoint ? serverUsername : ""
            self.password = hasLegacyEndpoint ? password : ""
        }
    }

    mutating func selectProfile(_ id: UUID?) {
        guard let id, let profile = book.profiles.first(where: { $0.id == id }) else {
            beginNewDraft()
            return
        }
        selectedProfileID = profile.id
        name = profile.name
        host = profile.host
        port = profile.port
        username = profile.username
        password = profile.password
    }

    mutating func beginNewDraft() {
        // A new profile never inherits the active host/credentials; only
        // the port is prefilled. The baseline legacy settings stay reserved
        // for discardChanges() reconstruction of the saved state.
        selectedProfileID = nil
        name = ""
        host = ""
        port = IOSServerProfiles.defaultNewProfilePort
        username = ""
        password = ""
    }

    mutating func discardChanges(book: IOSServerProfileBook,
                                 selectedProfileID: UUID?,
                                 serverHost: String,
                                 serverPort: String,
                                 serverUsername: String,
                                 password: String) {
        self = IOSServerProfileEditorState(book: book,
                                           selectedProfileID: selectedProfileID,
                                           serverHost: serverHost,
                                           serverPort: serverPort,
                                           serverUsername: serverUsername,
                                           password: password)
    }

    @discardableResult
    mutating func save(to defaults: UserDefaults) -> IOSServerProfile? {
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedName.isEmpty else { return nil }
        let profile = IOSServerProfile(id: selectedProfileID ?? UUID(), name: trimmedName,
                                       host: host, port: port, username: username, password: password)
        let updatedBook = IOSServerProfiles.upsert(profile, in: book)
        guard IOSServerProfiles.save(updatedBook, to: defaults) else { return nil }
        book = updatedBook
        selectedProfileID = profile.id
        name = profile.name
        host = profile.host
        port = profile.port
        username = profile.username
        password = profile.password
        return profile
    }

    @discardableResult
    mutating func deleteSelected(to defaults: UserDefaults) -> IOSServerProfileBook? {
        guard let id = selectedProfileID else { return nil }
        let updatedBook = IOSServerProfiles.delete(id: id, from: book, defaults: defaults)
        book = updatedBook
        beginNewDraft()
        return updatedBook
    }
}

/// Validation outcome for the server editor, in display order.
/// The associated value is the existing localized key, never new catalog text.
enum IOSServerProfileValidation: Equatable {
    case valid
    case serverRequired
    case portRange
    case usernameRequired
    case profileNameRequired

    var localizedKey: String? {
        switch self {
        case .valid: return nil
        case .serverRequired: return "settings.error_server_required"
        case .portRange: return "settings.error_port_range"
        case .usernameRequired: return "settings.error_username_required"
        case .profileNameRequired: return "settings.error_profile_name_required"
        }
    }
}

enum IOSServerProfiles {
    /// Port prefill for a brand-new profile draft. No host is prefilled:
    /// a fresh install must not connect before the user enters a target.
    static let defaultNewProfilePort = "5300"

    /// `host:port` label, or an em dash when there is no host yet (fresh
    /// install, or a blank new draft). Keeps the endpoint readable without
    /// inventing a target.
    static func endpointLabel(host: String, port: String) -> String {
        let trimmedHost = host.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedPort = port.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedHost.isEmpty else { return "—" }
        return trimmedPort.isEmpty ? trimmedHost : "\(trimmedHost):\(trimmedPort)"
    }

    /// Save-time validation in the same priority order the form has always
    /// used: server, port, username, then profile name.
    static func validation(name: String, host: String, port: String, username: String) -> IOSServerProfileValidation {
        if host.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { return .serverRequired }
        let portText = port.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let value = UInt16(portText), value > 0 else { return .portRange }
        if username.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { return .usernameRequired }
        if name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { return .profileNameRequired }
        return .valid
    }

    static let storageKey = "ios_server_profiles_v1"

    static func load(from defaults: UserDefaults) -> IOSServerProfileBook {
        guard let data = defaults.data(forKey: storageKey),
              let book = try? JSONDecoder().decode(IOSServerProfileBook.self, from: data) else { return IOSServerProfileBook() }
        let ids = Set(book.profiles.map(\.id))
        return IOSServerProfileBook(profiles: book.profiles,
                                    activeProfileID: book.activeProfileID.flatMap { ids.contains($0) ? $0 : nil })
    }

    @discardableResult
    static func save(_ book: IOSServerProfileBook, to defaults: UserDefaults) -> Bool {
        guard let data = try? JSONEncoder().encode(book) else { return false }
        defaults.set(data, forKey: storageKey)
        return true
    }

    @discardableResult
    static func upsert(_ profile: IOSServerProfile,
                       activating: Bool = true,
                       in book: IOSServerProfileBook) -> IOSServerProfileBook {
        var updated = book
        if let index = updated.profiles.firstIndex(where: { $0.id == profile.id }) {
            updated.profiles[index] = profile
        } else {
            updated.profiles.append(profile)
        }
        if activating { updated.activeProfileID = profile.id }
        return updated
    }

    @discardableResult
    static func select(id: UUID, in book: IOSServerProfileBook) -> IOSServerProfileBook {
        guard book.profiles.contains(where: { $0.id == id }) else { return book }
        var updated = book
        updated.activeProfileID = id
        return updated
    }

    @discardableResult
    static func delete(id: UUID, from defaults: UserDefaults) -> IOSServerProfileBook {
        delete(id: id, from: load(from: defaults), defaults: defaults)
    }

    @discardableResult
    static func delete(id: UUID, from book: IOSServerProfileBook,
                       defaults: UserDefaults) -> IOSServerProfileBook {
        var updated = book
        updated.profiles.removeAll { $0.id == id }
        if updated.activeProfileID == id { updated.activeProfileID = nil }
        _ = save(updated, to: defaults)
        return updated
    }

    static func clear(from defaults: UserDefaults) {
        defaults.removeObject(forKey: storageKey)
    }
}
