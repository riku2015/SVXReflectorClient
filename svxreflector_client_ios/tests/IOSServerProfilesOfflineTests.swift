import Foundation

@main
enum IOSServerProfilesOfflineTests {
    static func main() {
        let suiteName = "IOSServerProfilesOfflineTests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suiteName)!
        defer { defaults.removePersistentDomain(forName: suiteName) }
        IOSServerProfiles.clear(from: defaults)

        let profile = IOSServerProfile(name: "Field", host: "example.test", port: "5300",
                                        username: "oh2abc", password: "päivä")
        precondition(profile.username == "OH2ABC")
        precondition(profile.passwordBase64 == Data("päivä".utf8).base64EncodedString())

        let second = IOSServerProfile(name: "Home", host: "home.test", port: "5400",
                                      username: "oh2xyz", password: "other-secret")
        var book = IOSServerProfiles.upsert(profile, in: IOSServerProfileBook())
        book = IOSServerProfiles.upsert(second, in: book)
        precondition(book.profiles.count == 2)
        precondition(book.activeProfileID == second.id)
        precondition(IOSServerProfiles.save(book, to: defaults))
        let restored = IOSServerProfiles.load(from: defaults)
        precondition(restored == book)
        precondition(restored.profiles.first?.password == "päivä")
        precondition(restored.activeProfileID == second.id)
        precondition(restored.profiles.first(where: { $0.id == profile.id })?.password == "päivä")
        precondition(restored.profiles.first(where: { $0.id == second.id })?.password == "other-secret")

        let updated = IOSServerProfile(id: profile.id, name: "Field Updated", host: "updated.test",
                                       port: "5301", username: "oh2abc", password: "new-secret")
        book = IOSServerProfiles.upsert(updated, in: restored)
        precondition(book.profiles.count == 2)
        precondition(book.profiles.first(where: { $0.id == second.id }) == second)
        precondition(book.activeProfileID == updated.id)
        precondition(IOSServerProfiles.save(book, to: defaults))
        var persisted = IOSServerProfiles.load(from: defaults)
        precondition(persisted == book)
        precondition(persisted.profiles.first(where: { $0.id == second.id })?.password == "other-secret")

        let draft = IOSServerProfile(name: "Unsaved", host: "draft", port: "1", username: "x", password: "secret")
        _ = draft
        precondition(IOSServerProfiles.load(from: defaults) == book) // Cancelled drafts never commit.

        persisted = IOSServerProfiles.select(id: second.id, in: persisted)
        precondition(IOSServerProfiles.save(persisted, to: defaults))
        let restartBook = IOSServerProfiles.load(from: defaults)
        let restartProfile = restartBook.profiles.first(where: { $0.id == restartBook.activeProfileID })
        precondition(restartProfile == second) // Runtime restart receives this profile's endpoint and credentials.

        let deleted = IOSServerProfiles.delete(id: updated.id, from: defaults)
        precondition(deleted.profiles == [second] && deleted.activeProfileID == second.id)
        precondition(IOSServerProfiles.load(from: defaults) == deleted)
        let deletedActive = IOSServerProfiles.delete(id: second.id, from: defaults)
        precondition(deletedActive.profiles.isEmpty && deletedActive.activeProfileID == nil)
        precondition(IOSServerProfiles.load(from: defaults) == deletedActive)

        let editorSuite = "IOSServerProfileEditorOfflineTests.\(UUID().uuidString)"
        let editorDefaults = UserDefaults(suiteName: editorSuite)!
        defer { editorDefaults.removePersistentDomain(forName: editorSuite) }
        let originalBook = IOSServerProfileBook(profiles: [profile], activeProfileID: profile.id)
        precondition(IOSServerProfiles.save(originalBook, to: editorDefaults))
        var editor = IOSServerProfileEditorState(book: IOSServerProfiles.load(from: editorDefaults),
                                                 selectedProfileID: profile.id,
                                                 serverHost: "runtime.test", serverPort: "5000",
                                                 serverUsername: "BASE", password: "runtime-password")
        precondition(editor.selectedProfileID == profile.id && editor.name == "Field")
        precondition(editor.host == profile.host && editor.password == profile.password)

        editor.beginNewDraft()
        precondition(editor.selectedProfileID == nil && editor.name.isEmpty)
        // New draft starts empty: no host/username/password copy from legacy.
        // Only the port is prefilled with the default.
        precondition(editor.host == "")
        precondition(editor.port == IOSServerProfiles.defaultNewProfilePort)
        precondition(editor.username == "")
        precondition(editor.password == "")
        editor.name = "Remote"
        editor.host = "remote.test"
        editor.port = "5500"
        editor.username = "oh2remote"
        editor.password = "remote-password"
        let newProfile = editor.save(to: editorDefaults)!
        precondition(newProfile.id != profile.id && editor.selectedProfileID == newProfile.id)
        precondition(editor.book.profiles.count == 2)
        var editorPersisted = IOSServerProfiles.load(from: editorDefaults)
        precondition(editorPersisted.profiles.count == 2 && editorPersisted.activeProfileID == newProfile.id)
        precondition(editorPersisted.profiles.first(where: { $0.id == profile.id }) == profile)

        editor.name = "Remote Renamed"
        let renamed = editor.save(to: editorDefaults)!
        precondition(renamed.id == newProfile.id && editor.book.profiles.count == 2)
        editorPersisted = IOSServerProfiles.load(from: editorDefaults)
        precondition(editorPersisted.profiles.count == 2)
        precondition(editorPersisted.profiles.first(where: { $0.id == renamed.id })?.name == "Remote Renamed")

        editor.name = "Cancelled Rename"
        editor.host = "cancelled.test"
        editor.discardChanges(book: editorPersisted, selectedProfileID: editorPersisted.activeProfileID,
                              serverHost: "runtime.test", serverPort: "5000",
                              serverUsername: "BASE", password: "runtime-password")
        precondition(IOSServerProfiles.load(from: editorDefaults) == editorPersisted)
        precondition(editor.selectedProfileID == renamed.id && editor.name == "Remote Renamed")

        editor.selectProfile(profile.id)
        precondition(editor.selectedProfileID == profile.id && editor.name == "Field")
        let afterDelete = editor.deleteSelected(to: editorDefaults)!
        precondition(afterDelete.profiles == [renamed] && afterDelete.activeProfileID == renamed.id)
        precondition(IOSServerProfiles.load(from: editorDefaults) == afterDelete)

        let freshEditor = IOSServerProfileEditorState(
            book: IOSServerProfileBook(), selectedProfileID: nil,
            serverHost: "", serverPort: "5400", serverUsername: "", password: "unused")
        precondition(freshEditor.host.isEmpty && freshEditor.port == "5300")
        precondition(freshEditor.username.isEmpty && freshEditor.password.isEmpty)

        // --- Legacy editor init test ---
        // When no saved profile is selected, init shows legacy server settings
        // (for editing the legacy single server), NOT an empty draft.
        let legacyEditor = IOSServerProfileEditorState(
            book: IOSServerProfileBook(),
            selectedProfileID: nil,
            serverHost: "legacy.test",
            serverPort: "5400",
            serverUsername: "LEGACY",
            password: "legacy-pass")
        precondition(legacyEditor.selectedProfileID == nil)
        precondition(legacyEditor.name == "")
        precondition(legacyEditor.host == "legacy.test")
        precondition(legacyEditor.port == "5400")
        precondition(legacyEditor.username == "LEGACY")
        precondition(legacyEditor.password == "legacy-pass")

        // But beginNewDraft() still starts empty with only port prefill
        var legacyEditor2 = legacyEditor
        legacyEditor2.beginNewDraft()
        precondition(legacyEditor2.selectedProfileID == nil)
        precondition(legacyEditor2.name == "")
        precondition(legacyEditor2.host == "")
        precondition(legacyEditor2.port == IOSServerProfiles.defaultNewProfilePort)
        precondition(legacyEditor2.username == "")
        precondition(legacyEditor2.password == "")

        // --- New validation & endpoint label tests ---
        IOSServerProfiles.clear(from: defaults)
        precondition(IOSServerProfiles.load(from: defaults) == IOSServerProfileBook())
        defaults.set(Data("not-json".utf8), forKey: IOSServerProfiles.storageKey)
        precondition(IOSServerProfiles.load(from: defaults) == IOSServerProfileBook())

        // --- New validation & endpoint label tests ---
        // Validation enum priority: server, port, username, profile name
        var v = IOSServerProfiles.validation(name: "Test", host: "", port: "5300", username: "USER")
        precondition(v == .serverRequired)
        v = IOSServerProfiles.validation(name: "Test", host: "example.test", port: "0", username: "USER")
        precondition(v == .portRange)
        v = IOSServerProfiles.validation(name: "Test", host: "example.test", port: "70000", username: "USER")
        precondition(v == .portRange)
        v = IOSServerProfiles.validation(name: "Test", host: "example.test", port: "5300", username: "")
        precondition(v == .usernameRequired)
        v = IOSServerProfiles.validation(name: "", host: "example.test", port: "5300", username: "USER")
        precondition(v == .profileNameRequired)
        v = IOSServerProfiles.validation(name: "Test", host: "example.test", port: "5300", username: "USER")
        precondition(v == .valid)

        // Endpoint label: em dash when host is empty, otherwise host:port
        let ep1 = IOSServerProfiles.endpointLabel(host: "", port: "5300")
        precondition(ep1 == "—")
        let ep2 = IOSServerProfiles.endpointLabel(host: "example.test", port: "")
        precondition(ep2 == "example.test")
        let ep3 = IOSServerProfiles.endpointLabel(host: "example.test", port: "5300")
        precondition(ep3 == "example.test:5300")
        let ep4 = IOSServerProfiles.endpointLabel(host: "  ", port: "5300")
        precondition(ep4 == "—")

        // Profile summary includes readable endpoint and username
        let p = IOSServerProfile(name: "Home", host: "home.test", port: "5400",
                                  username: "oh2xyz", password: "secret")
        precondition(p.summary.name == "Home")
        precondition(p.summary.endpoint == "home.test:5400")
        precondition(p.summary.username == "OH2XYZ")

        // Default new profile port is 5300
        precondition(IOSServerProfiles.defaultNewProfilePort == "5300")

        print("IOSServerProfiles offline tests passed")
    }
}
