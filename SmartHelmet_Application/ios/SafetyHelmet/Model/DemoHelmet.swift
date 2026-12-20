import Foundation

/// 헬멧 없이 앱을 시험하는 시뮬레이터 (시뮬레이터 실행·발표 예비용).
/// 펌웨어와 같은 응답 규칙(위험 → 30초 응답 대기 → 무응답 비상)을 흉내 낸다.
enum DemoScenario: String, CaseIterable, Identifiable {
    case normal = "정상 작업"
    case heatExhaustion = "열탈진 진행"
    case heatStroke = "열사병"
    case heartRate = "빠른 심박"
    case hyperventilation = "과호흡"
    case stress = "스트레스"
    case alcohol = "알코올 감지"
    case notWorn = "헬멧 미착용"
    case syncope = "실신 (쓰러짐)"
    case lowConscious = "의식 저하 (고체온 + 무동작)"
    case sos = "SOS 버튼"
    var id: String { rawValue }
}

@MainActor
final class DemoHelmet {
    var scenario: DemoScenario = .normal { didSet { restart() } }

    private var t = 0
    private var seq: UInt8 = 0
    private var dangerHandled = false
    private var waitLeft = 0
    private var noResponse = false
    private var sos = false
    private var ack = false
    private var lastLevel: AlertLevel = .normal

    func restart() {
        t = 0; dangerHandled = false; waitLeft = 0; noResponse = false; ack = false
        sos = scenario == .sos
    }

    func handle(_ cmd: HelmetCommand) {
        switch cmd {
        case .ack: ack = true
        case .call: waitLeft = 30
        case .clear: sos = false; noResponse = false; waitLeft = 0
        case .calibrate: break
        }
    }

    /// 작업자가 헬멧 버튼을 짧게 누른 것
    func workerPressedButton() {
        waitLeft = 0
        noResponse = false
    }

    /// 1초에 한 번 호출
    func tick() -> Vitals {
        t += 1
        seq &+= 1
        let noise = { (a: Double) in Double.random(in: -a...a) }

        var v = Vitals()
        v.seq = seq
        v.uptime = 300 + t
        v.flags = [.worn, .mq3Ready, .hrValid]
        var core = 36.8 + noise(0.05)
        v.outerTemp = 33.6 + noise(0.05)
        v.ambientTemp = 29.5 + noise(0.2)
        v.humidity = 62 + noise(1)
        v.heatIndex = 30.4 + noise(0.2)
        v.heartRate = 82 + Int(noise(3))
        v.respRate = 15 + Int(noise(1.5))
        v.gsrScore = 10 + Int(noise(5))
        v.alcoholRaw = 700 + Int(noise(30))
        v.distanceMm = 22 + Int(noise(3))
        v.gps = GPSInfo(latitude: 37.5665 + noise(0.0003), longitude: 126.9780 + noise(0.0003),
                        satellites: 8, dataFlowing: true, hasFix: true, fixAge: 0)
        var causes: AlertCauses = []
        var moving = true
        var fallen = false
        var still = 0

        switch scenario {
        case .normal, .sos:
            break
        case .heatExhaustion:
            // 체온과 심박이 서서히 오른다 → 주의, 이후 위험
            core = min(37.0 + Double(t) * 0.02, 38.6)
            v.heartRate = min(95 + t, 128) + Int(noise(2))
            v.ambientTemp = 33.5
            v.heatIndex = 38.2
        case .heatStroke:
            core = min(38.2 + Double(t) * 0.03, 39.7)
            v.heartRate = 130 + Int(noise(3))
            v.ambientTemp = 35
            v.heatIndex = 41
        case .heartRate:
            v.heartRate = min(90 + t * 2, 148) + Int(noise(2))
        case .hyperventilation:
            moving = false
            v.respRate = min(15 + t / 2, 30)
            v.heartRate = min(85 + t / 2, 105) + Int(noise(2))
        case .stress:
            v.gsrScore = min(10 + t * 3, 95)
            v.heartRate = min(85 + t, 105) + Int(noise(2))
        case .alcohol:
            v.alcoholRaw = min(900 + t * 60, 2300)
            if v.alcoholRaw > 1600 { causes.insert(.alcohol) }
        case .notWorn:
            v.flags.remove(.worn)
            v.flags.remove(.hrValid)
            v.heartRate = nil
            v.respRate = nil
            v.distanceMm = 180
            causes.insert(.notWorn)
        case .syncope:
            // 8초에 쓰러짐 → 누운 채 10초 무동작 → 실신 의심
            moving = t < 8
            fallen = t >= 8
            still = max(0, t - 8)
            if t >= 18 { causes.insert(.syncope) }
        case .lowConscious:
            core = 38.4 + noise(0.05)
            v.heartRate = 118 + Int(noise(3))
            v.heatIndex = 36
            moving = t < 5
            still = max(0, t - 5)
            if still >= 20 { causes.insert(.lowConscious) }
        }

        v.coreTemp = core
        v.skinTemp = core - 1.2

        // 펌웨어와 같은 기준 (데모라 지속 시간은 짧게)
        if v.flags.contains(.worn) {
            let hot = (v.heatIndex ?? 0) >= 32
            let coreHigh = core >= (hot ? 37.8 : 38.0)
            let hr = v.heartRate ?? 0
            let hrHigh = hr >= 120 && t > 20
            if coreHigh || hrHigh { causes.insert(.heatExhCaution) }
            if coreHigh && hrHigh { causes.insert(.heatExhDanger) }
            if core >= 39.0 { causes.insert(.heatStroke) }
            if hr > 110 { causes.insert(.hrCaution) }
            if hr > 140 { causes.insert(.hrDanger) }
            let resp = moving ? 0 : (v.respRate ?? 0)
            if resp > 20 { causes.insert(.hyperCaution) }
            if resp > 24 { causes.insert(.hyperDanger) }
            let hrScore = max(0, min(100, (hr - 70) * 100 / 70))
            v.stressScore = (v.gsrScore * 60 + hrScore * 40) / 100
            if v.stressScore >= 40 { causes.insert(.stressCaution) }
            if v.stressScore >= 70 { causes.insert(.stressDanger) }
        }

        if moving { v.flags.insert(.moving) }
        v.posture = PostureInfo(tiltDeg: fallen ? 82 : 6 + Int(noise(3)), calibrated: true,
                                lying: fallen, fallDetected: fallen, stillSeconds: still)

        // 응답 요청 규칙
        let healthDanger = !causes.isDisjoint(with: [.heatExhDanger, .heatStroke, .hrDanger, .hyperDanger,
                                                     .stressDanger, .syncope, .lowConscious])
        if healthDanger && !dangerHandled && waitLeft == 0 { dangerHandled = true; waitLeft = 30 }
        if !healthDanger { dangerHandled = false }
        if waitLeft > 0 {
            waitLeft -= 1
            if waitLeft == 0 { noResponse = true }
        }
        if sos { causes.insert(.sos) }
        if noResponse { causes.insert(.noResponse) }

        v.causes = causes
        v.level = causes.level
        if v.level > lastLevel || v.level == .normal { ack = false }
        lastLevel = v.level
        if waitLeft > 0 { v.flags.insert(.waitResponse); v.responseLeft = waitLeft }
        if ack { v.flags.insert(.managerAck) }
        // 헬멧과 같이 좌표는 위험·비상일 때만
        if v.level < .danger { v.gps?.latitude = nil; v.gps?.longitude = nil }
        return v
    }
}
