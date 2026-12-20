import Foundation

/// 등록된 작업자 한 명. 헬멧 번호로 헬멧과 짝지어진다.
struct Worker: Identifiable, Codable, Hashable {
    var id = UUID()
    var name: String
    var phone: String = ""
    var team: String = ""        // 소속·작업 구역
    var helmetID: String = ""    // "01" (헬멧 BLE 이름 SmartHelmet-01). 비어 있으면 헬멧 없음
    var note: String = ""        // 지병·혈액형 등 응급 시 참고

    var helmetLabel: String { helmetID.isEmpty ? "헬멧 없음" : "헬멧 \(helmetID)" }
}

/// 헬멧 번호 표기를 "01" 처럼 맞춘다
enum HelmetID {
    static let namePrefix = "SmartHelmet-"

    static func normalize(_ s: String) -> String {
        let t = s.trimmingCharacters(in: .whitespaces)
        if let n = Int(t) { return String(format: "%02d", n) }
        return t
    }

    /// 광고 이름 "SmartHelmet-02" → "02"
    static func from(name: String?) -> String? {
        guard let name, name.hasPrefix(namePrefix) else { return nil }
        let id = String(name.dropFirst(namePrefix.count))
        return id.isEmpty ? nil : normalize(id)
    }
}
