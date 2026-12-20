import CoreBluetooth
import SwiftUI

// 펌웨어 Protocol.h 와 1:1로 맞춘 BLE 통신 규약 (v4: 위험 신호 8종 + 헬멧 번호. 이전 버전도 읽음)

enum HelmetUUID {
    static let service = CBUUID(string: "7A1E0001-6B2C-4F3D-9E8A-5C4B3A2D1E0F")
    static let vitals  = CBUUID(string: "7A1E0002-6B2C-4F3D-9E8A-5C4B3A2D1E0F")
    static let command = CBUUID(string: "7A1E0003-6B2C-4F3D-9E8A-5C4B3A2D1E0F")
}

enum HelmetCommand: UInt8 {
    case ack = 0x01    // 경보 확인 → 헬멧 부저 끔
    case call = 0x02   // 작업자 호출 → 진동·부저, 30초 안에 버튼 응답 요구
    case clear = 0x03  // SOS·무응답 고정 경보 해제
    case calibrate = 0x04  // 기준 자세 보정 (작업자가 똑바로 서서 가만히 있을 때)

    var title: String {
        switch self {
        case .ack: "경보 확인"
        case .call: "작업자 호출"
        case .clear: "경보 해제"
        case .calibrate: "기준 자세 보정"
        }
    }
}

// MARK: - 경보 단계

enum AlertLevel: Int, Codable, Comparable, CaseIterable, Sendable {
    case normal = 0, caution, danger, emergency

    static func < (a: Self, b: Self) -> Bool { a.rawValue < b.rawValue }

    var title: String {
        switch self {
        case .normal: "정상"
        case .caution: "주의"
        case .danger: "위험"
        case .emergency: "비상"
        }
    }

    var color: Color {
        switch self {
        case .normal: Color(red: 0.13, green: 0.62, blue: 0.35)
        case .caution: Color(red: 0.93, green: 0.58, blue: 0.0)
        case .danger: Color(red: 0.86, green: 0.16, blue: 0.16)
        case .emergency: Color(red: 0.55, green: 0.0, blue: 0.12)
        }
    }

    var symbol: String {
        switch self {
        case .normal: "checkmark.shield.fill"
        case .caution: "exclamationmark.triangle.fill"
        case .danger: "exclamationmark.octagon.fill"
        case .emergency: "light.beacon.max.fill"
        }
    }
}

// MARK: - 상태 비트

struct HelmetFlags: OptionSet, Sendable {
    let rawValue: UInt8
    static let worn         = HelmetFlags(rawValue: 1 << 0)
    static let moving       = HelmetFlags(rawValue: 1 << 1)
    static let band         = HelmetFlags(rawValue: 1 << 2)
    static let mq3Ready     = HelmetFlags(rawValue: 1 << 3)
    static let hrValid      = HelmetFlags(rawValue: 1 << 4)
    static let waitResponse = HelmetFlags(rawValue: 1 << 5)
    static let managerAck   = HelmetFlags(rawValue: 1 << 6)
}

// MARK: - 경보 원인 (v4: 위험 신호 8종 + 작업자 응답)

struct AlertCauses: OptionSet, Codable, Sendable, Hashable {
    let rawValue: UInt16
    static let heatExhCaution = AlertCauses(rawValue: 1 << 0)   // 1) 열탈진 주의
    static let heatExhDanger  = AlertCauses(rawValue: 1 << 1)   // 1) 열탈진 위험
    static let heatStroke     = AlertCauses(rawValue: 1 << 2)   // 2) 열사병
    static let hrCaution      = AlertCauses(rawValue: 1 << 3)   // 3) 심박 주의
    static let hrDanger       = AlertCauses(rawValue: 1 << 4)   // 3) 심박 위험
    static let hyperCaution   = AlertCauses(rawValue: 1 << 5)   // 4) 과호흡 주의
    static let hyperDanger    = AlertCauses(rawValue: 1 << 6)   // 4) 과호흡 위험
    static let stressCaution  = AlertCauses(rawValue: 1 << 7)   // 5) 스트레스 주의
    static let stressDanger   = AlertCauses(rawValue: 1 << 8)   // 5) 스트레스 위험
    static let alcohol        = AlertCauses(rawValue: 1 << 9)   // 6) 알코올
    static let notWorn        = AlertCauses(rawValue: 1 << 10)  // 7) 미착용
    static let syncope        = AlertCauses(rawValue: 1 << 11)  // 8) 실신
    static let lowConscious   = AlertCauses(rawValue: 1 << 12)  // 8) 의식 저하
    static let sos            = AlertCauses(rawValue: 1 << 13)
    static let noResponse     = AlertCauses(rawValue: 1 << 14)

    static let emergencySet: AlertCauses = [.syncope, .lowConscious, .sos, .noResponse]
    static let dangerSet: AlertCauses = [.heatExhDanger, .heatStroke, .hrDanger, .hyperDanger, .stressDanger, .alcohol]
    static let cautionSet: AlertCauses = [.heatExhCaution, .hrCaution, .hyperCaution, .stressCaution, .notWorn]

    /// 위험한 순서대로
    static let ordered: [AlertCauses] = [
        .sos, .syncope, .lowConscious, .noResponse,
        .heatStroke, .heatExhDanger, .hrDanger, .hyperDanger, .stressDanger, .alcohol,
        .heatExhCaution, .hrCaution, .hyperCaution, .stressCaution, .notWorn,
    ]

    /// 펌웨어 evaluate()와 같은 규칙으로 단계를 계산
    var level: AlertLevel {
        if !isDisjoint(with: Self.emergencySet) { return .emergency }
        if !isDisjoint(with: Self.dangerSet) { return .danger }
        if !isDisjoint(with: Self.cautionSet) { return .caution }
        return .normal
    }

    /// 개별 원인 목록. 같은 항목의 "주의"는 "위험"이 있으면 뺀다.
    var items: [AlertCauses] {
        var list = Self.ordered.filter { contains($0) }
        if contains(.heatExhDanger) || contains(.heatStroke) { list.removeAll { $0 == .heatExhCaution } }
        if contains(.hrDanger) { list.removeAll { $0 == .hrCaution } }
        if contains(.hyperDanger) { list.removeAll { $0 == .hyperCaution } }
        if contains(.stressDanger) { list.removeAll { $0 == .stressCaution } }
        return list
    }

    var summary: String { items.map(\.title).joined(separator: ", ") }

    var title: String {
        switch self {
        case .heatExhCaution: "열탈진 주의"
        case .heatExhDanger: "열탈진 위험 (고체온 + 빠른 심박)"
        case .heatStroke: "열사병 위험 (체온 39°C 이상)"
        case .hrCaution: "심박 주의 (110 초과)"
        case .hrDanger: "심박 위험 (140 초과)"
        case .hyperCaution: "과호흡 주의"
        case .hyperDanger: "과호흡 위험"
        case .stressCaution: "스트레스 주의"
        case .stressDanger: "급성 스트레스 위험"
        case .alcohol: "알코올 감지"
        case .notWorn: "헬멧 미착용"
        case .syncope: "실신 의심 (쓰러진 뒤 무동작)"
        case .lowConscious: "의식 저하 의심"
        case .sos: "작업자 SOS"
        case .noResponse: "작업자 무응답 (30초)"
        default: summary
        }
    }

    var symbol: String { Hazard.of(self)?.symbol ?? (self == .sos ? "exclamationmark.bubble.fill" : "person.fill.questionmark") }

    /// 관리자 조치 가이드 (현장 안전보건 매뉴얼에 맞게 고쳐 쓸 것)
    var guidance: [String] {
        switch self {
        case .heatExhCaution:
            ["작업을 멈추고 그늘·시원한 곳에서 휴식", "시원한 물이나 이온음료 섭취", "10~15분 후 상태 다시 확인"]
        case .heatExhDanger:
            ["즉시 작업 중지, 그늘·냉방 장소로 이동", "옷을 느슨하게, 물·얼음으로 몸 식히기",
             "30분 안에 나아지지 않으면 병원 이송"]
        case .heatStroke:
            ["즉시 작업 중지, 바로 119 신고 준비", "그늘로 옮겨 옷을 벗기고 물·얼음·부채로 빠르게 식히기",
             "의식이 흐리거나 말이 어눌하면 바로 119", "의식이 없으면 물을 먹이지 않기"]
        case .hrCaution:
            ["작업자에게 연락해 상태 확인", "잠시 앉아서 쉬도록 안내", "더위·과로 여부 확인"]
        case .hrDanger:
            ["즉시 작업 중지, 앉혀서 휴식", "가슴 통증·어지럼·호흡 곤란이 있으면 119",
             "쉬어도 5분 넘게 계속 빠르면 의료진 확인"]
        case .hyperCaution:
            ["작업자에게 연락해 상태 확인", "잠시 쉬면서 천천히 호흡하도록 안내"]
        case .hyperDanger:
            ["작업 중지, 안전한 곳에 앉혀 휴식", "4초 들이쉬고 6초 내쉬도록 안내 (봉투 호흡은 하지 않기)",
             "손발 저림·가슴 통증·의식 흐림이 있으면 119"]
        case .stressCaution:
            ["작업자에게 연락해 상태 확인", "무리한 작업인지 확인, 짧은 휴식"]
        case .stressDanger:
            ["작업 중지, 조용한 곳에서 휴식", "동료나 관리자가 곁에서 상태 확인",
             "심박·호흡이 함께 높으면 의료진 확인"]
        case .alcohol:
            ["작업 투입 중지, 대면 확인", "음주 측정기로 재확인", "MQ-3는 땀·소독제에도 반응할 수 있음"]
        case .notWorn:
            ["작업자에게 안전모 착용 지시", "착용 센서 위치(정수리) 확인"]
        case .syncope:
            ["즉시 현장으로 이동, 이름을 부르며 어깨를 두드려 의식 확인",
             "반응이 없으면 바로 119 신고, 호흡 확인",
             "머리·목을 다쳤을 수 있으니 함부로 일으키지 않기",
             "의식이 돌아와도 바로 작업에 복귀시키지 않기"]
        case .lowConscious:
            ["즉시 현장으로 이동해 의식 확인 (이름 부르기, 어깨 두드리기)",
             "반응이 둔하거나 없으면 바로 119 신고",
             "더운 곳이면 그늘로 옮기고 몸 식히기, 억지로 물 먹이지 않기",
             "호흡이 없으면 심폐소생술"]
        case .sos:
            ["즉시 작업자 위치로 이동", "연락이 안 되면 119 신고 준비", "상황 정리 후 '경보 해제'"]
        case .noResponse:
            ["위험 경보 후 30초 동안 버튼 응답 없음", "즉시 현장 확인, 의식 확인",
             "의식이 없으면 119 신고"]
        default: []
        }
    }

    /// 프로토콜 v1~v3 헬멧의 원인 비트를 v4로 옮긴다 (펌웨어를 아직 안 바꾼 헬멧용)
    static func fromLegacyV3(_ raw: UInt16) -> AlertCauses {
        var c: AlertCauses = []
        let map: [(UInt16, AlertCauses)] = [
            (1 << 0, .heatExhCaution), (1 << 1, .heatExhDanger), (1 << 2, .lowConscious),
            (1 << 3, .stressCaution), (1 << 4, .stressDanger), (1 << 5, .notWorn), (1 << 6, .alcohol),
            (1 << 7, .sos), (1 << 8, .noResponse), (1 << 9, .syncope),
        ]
        for (bit, cause) in map where raw & bit != 0 { c.insert(cause) }
        return c
    }
}

// MARK: - 위험 신호 8종

enum Hazard: Int, CaseIterable, Identifiable, Sendable {
    case heatExhaustion = 1, heatStroke, heartRate, hyperventilation, stress, alcohol, wear, consciousness
    var id: Int { rawValue }

    var title: String {
        switch self {
        case .heatExhaustion: "열탈진"
        case .heatStroke: "열사병"
        case .heartRate: "심박"
        case .hyperventilation: "과호흡"
        case .stress: "스트레스"
        case .alcohol: "알코올"
        case .wear: "헬멧 착용"
        case .consciousness: "실신·의식 저하"
        }
    }

    var symbol: String {
        switch self {
        case .heatExhaustion: "thermometer.sun.fill"
        case .heatStroke: "flame.fill"
        case .heartRate: "heart.fill"
        case .hyperventilation: "lungs.fill"
        case .stress: "brain.head.profile"
        case .alcohol: "wineglass.fill"
        case .wear: "person.crop.circle.badge.checkmark"
        case .consciousness: "figure.fall"
        }
    }

    var sensor: String {
        switch self {
        case .heatExhaustion, .heatStroke: "DS18B20 체온 · DHT22 · MAX30102"
        case .heartRate: "MAX30102"
        case .hyperventilation: "MAX30102 · MPU-9250"
        case .stress: "Grove GSR · MAX30102"
        case .alcohol: "MQ-3"
        case .wear: "VL53L1X"
        case .consciousness: "MPU-9250 · MAX30102"
        }
    }

    /// 판단 기준 (헬멧 펌웨어 Config.h 와 같은 값)
    var criteria: String {
        switch self {
        case .heatExhaustion: "주의: 추정 체온 38.0°C↑ (체감 32°C↑이면 37.8) 또는 심박 120↑ 60초\n위험: 둘 다"
        case .heatStroke: "위험: 추정 체온 39.0°C↑"
        case .heartRate: "주의: 110 초과 · 위험: 140 초과 (10초 지속)"
        case .hyperventilation: "주의: 20회/분 초과 · 위험: 24회 초과 (정지 중, 10초 지속)"
        case .stress: "점수 = GSR 60% + 심박 40%\n주의: 40 · 위험: 70 (10초 지속)"
        case .alcohol: "위험: MQ-3 값 1600 초과 3초 (예열 90초 후)"
        case .wear: "주의: 머리까지 거리 95mm 초과 (35mm 미만이면 착용)"
        case .consciousness: "비상: 쓰러짐 후 누운 채 10초 무동작 / 고체온 + 20초 무동작 / 고체온 중 심박 소실·급감 / 기운 채 30초 무동작"
        }
    }

    var causes: AlertCauses {
        switch self {
        case .heatExhaustion: [.heatExhCaution, .heatExhDanger]
        case .heatStroke: .heatStroke
        case .heartRate: [.hrCaution, .hrDanger]
        case .hyperventilation: [.hyperCaution, .hyperDanger]
        case .stress: [.stressCaution, .stressDanger]
        case .alcohol: .alcohol
        case .wear: .notWorn
        case .consciousness: [.syncope, .lowConscious]
        }
    }

    static func of(_ cause: AlertCauses) -> Hazard? { allCases.first { $0.causes.contains(cause) } }

    /// 이 항목의 현재 단계
    func level(in causes: AlertCauses) -> AlertLevel { causes.intersection(self.causes).level }
}

// MARK: - GPS

struct GPSInfo: Equatable, Sendable {
    var latitude: Double?
    var longitude: Double?
    var satellites: Int?
    var dataFlowing = false   // GPS 모듈에서 데이터가 들어옴 (배선 OK)
    var hasFix = false        // 위치 유효
    var fixAge: Int?          // 마지막 위치 이후 지난 초

    /// 좌표가 있음 (헬멧은 위험·비상 경보일 때만 좌표를 보낸다)
    var hasLocation: Bool { latitude != nil && longitude != nil }

    var statusText: String {
        if hasLocation { return hasFix ? "실시간 위치" : "마지막 위치 · \(fixAge.map { "\($0)초 전" } ?? "시간 모름")" }
        if hasFix { return "위치 준비됨" }
        if dataFlowing { return "위성 찾는 중" }
        return "GPS 신호 없음"
    }
}

// MARK: - 자세 (MPU-9250)

struct PostureInfo: Equatable, Sendable {
    var tiltDeg: Int?        // 기준 자세에서 기운 각도
    var calibrated = false
    var lying = false        // 60° 넘게 기움
    var fallDetected = false // 쓰러짐 감지 후 아직 안 일어남
    var stillSeconds = 0

    var text: String {
        guard calibrated else { return "보정 필요" }
        if fallDetected { return "쓰러짐" }
        if lying { return "누움" }
        if let t = tiltDeg, t >= 30 { return "기울어짐" }
        return "똑바로"
    }
}

// MARK: - Vitals 패킷 (v1 32 / v2 44 / v3 48 / v4 50바이트, 리틀 엔디언)

struct Vitals: Equatable, Sendable {
    var seq: UInt8 = 0
    var level: AlertLevel = .normal
    var flags: HelmetFlags = []
    var causes: AlertCauses = []
    var skinTemp: Double?
    var outerTemp: Double?
    var coreTemp: Double?
    var ambientTemp: Double?
    var heatIndex: Double?
    var humidity: Double?
    var heartRate: Int?
    var respRate: Int?
    var stressScore: Int = 0
    var gsrScore: Int = 0
    var alcoholRaw: Int = 0
    var distanceMm: Int?
    var responseLeft: Int = 0
    var uptime: Int = 0
    var gps: GPSInfo?          // v2부터
    var posture: PostureInfo?  // v3부터
    var helmetID: Int?         // v4부터

    static let packetSizeV1 = 32
    static let packetSizeV2 = 44
    static let packetSizeV3 = 48
    static let packetSizeV4 = 50

    var worn: Bool { flags.contains(.worn) }
    var waitingResponse: Bool { flags.contains(.waitResponse) }
    var managerAcked: Bool { flags.contains(.managerAck) }
}

extension Vitals {
    init?(data: Data) {
        let b = [UInt8](data)
        guard b.count >= Self.packetSizeV1, (1...4).contains(b[0]) else { return nil }
        let need = [0, Self.packetSizeV1, Self.packetSizeV2, Self.packetSizeV3, Self.packetSizeV4][Int(b[0])]
        guard b.count >= need else { return nil }

        func u16(_ i: Int) -> UInt16 { UInt16(b[i]) | UInt16(b[i + 1]) << 8 }
        func i16(_ i: Int) -> Int16 { Int16(bitPattern: u16(i)) }
        func temp(_ i: Int) -> Double? { let v = i16(i); return v == Int16.min ? nil : Double(v) / 100 }
        func u8opt(_ i: Int) -> Int? { b[i] == 0xFF ? nil : Int(b[i]) }

        seq = b[1]
        level = AlertLevel(rawValue: Int(b[2])) ?? .emergency
        flags = HelmetFlags(rawValue: b[3])
        causes = b[0] >= 4 ? AlertCauses(rawValue: u16(4)) : AlertCauses.fromLegacyV3(u16(4))
        skinTemp = temp(6)
        outerTemp = temp(8)
        coreTemp = temp(10)
        ambientTemp = temp(12)
        heatIndex = temp(14)
        humidity = u16(16) == 0xFFFF ? nil : Double(u16(16)) / 10
        heartRate = u8opt(18)
        respRate = u8opt(19)
        stressScore = Int(b[20])
        gsrScore = Int(b[21])
        alcoholRaw = Int(u16(22))
        distanceMm = u16(24) == 0xFFFF ? nil : Int(u16(24))
        responseLeft = Int(u16(26))
        uptime = Int(UInt32(u16(28)) | UInt32(u16(30)) << 16)

        if b[0] >= 2 {
            func i32(_ i: Int) -> Int32 { Int32(bitPattern: UInt32(u16(i)) | UInt32(u16(i + 2)) << 16) }
            let flags = b[41]
            var g = GPSInfo()
            g.dataFlowing = flags & 0x01 != 0
            g.hasFix = flags & 0x02 != 0
            // 개인정보 보호: 위험·비상 경보일 때만 좌표를 받아들인다 (헬멧도 평소엔 0을 보냄)
            let lat = i32(32), lon = i32(36)
            if level >= .danger && (lat != 0 || lon != 0) {
                g.latitude = Double(lat) / 1e7
                g.longitude = Double(lon) / 1e7
            }
            g.satellites = b[40] == 0xFF ? nil : Int(b[40])
            g.fixAge = u16(42) == 0xFFFF ? nil : Int(u16(42))
            gps = g
        }
        if b[0] >= 3 {
            var p = PostureInfo()
            p.tiltDeg = b[44] == 0xFF ? nil : Int(b[44])
            p.calibrated = b[45] & 0x01 != 0
            p.lying = b[45] & 0x02 != 0
            p.fallDetected = b[45] & 0x04 != 0
            p.stillSeconds = Int(u16(46))
            posture = p
        }
        if b[0] >= 4 { helmetID = Int(b[48]) }
    }
}
