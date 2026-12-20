import Foundation
import Observation

/// 기록에 남는 사건 하나
struct AlertEvent: Identifiable, Codable, Hashable {
    enum Kind: String, Codable { case alert, recovered, worker, manager, link }
    var id = UUID()
    var date = Date()
    var kind: Kind
    var level: AlertLevel
    var title: String
    var detail: String = ""
    var workerName: String = ""
    var helmetID: String = ""
}

/// 그래프용 1초 샘플
struct VitalSample: Identifiable {
    let id = UUID()
    let date: Date
    let coreTemp: Double?
    let heartRate: Int?
    let respRate: Int?
    let stress: Int
    let heatIndex: Double?
}

/// 헬멧 한 대의 실시간 상태
@MainActor
@Observable
final class HelmetState: Identifiable {
    nonisolated let helmetID: String
    nonisolated var id: String { helmetID }
    var link: BLEClient.Link = .disconnected
    var vitals: Vitals?
    var lastUpdate: Date?
    var history: [VitalSample] = []
    @ObservationIgnored var staleReported = false

    init(helmetID: String) { self.helmetID = helmetID }
}

/// 목록 정렬·표시용 작업자 상태 (위에 있을수록 먼저 봐야 함)
enum WorkerStatus: Int, Comparable {
    case emergency, danger, caution, signalLost, normal, offline, noHelmet

    static func < (a: Self, b: Self) -> Bool { a.rawValue < b.rawValue }

    init(_ level: AlertLevel) {
        switch level {
        case .emergency: self = .emergency
        case .danger: self = .danger
        case .caution: self = .caution
        case .normal: self = .normal
        }
    }

    var title: String {
        switch self {
        case .emergency: "비상"
        case .danger: "위험"
        case .caution: "주의"
        case .signalLost: "신호 끊김"
        case .normal: "정상"
        case .offline: "연결 안 됨"
        case .noHelmet: "헬멧 미지정"
        }
    }

    var level: AlertLevel? {
        switch self {
        case .emergency: .emergency
        case .danger: .danger
        case .caution: .caution
        case .normal: .normal
        default: nil
        }
    }
}

/// 앱 전체 상태: 작업자 명단, 헬멧별 실시간 값, 사건 기록, 알림
@MainActor
@Observable
final class FleetMonitor {
    enum AppTab: Hashable { case workers, log, settings }

    // 화면 이동
    var tab: AppTab = .workers
    var path: [UUID] = []

    private(set) var radio: BLEClient.Radio = .unknown
    private(set) var helmets: [String: HelmetState] = [:]
    private(set) var events: [AlertEvent] = []
    private(set) var now = Date()          // 1초마다 갱신 → "n초 전" 표시용

    var workers: [Worker] = [] { didSet { saveWorkers() } }

    var demoMode = false {
        didSet {
            guard demoMode != oldValue else { return }
            helmets.removeAll()
            path.removeAll()
            if demoMode {
                ble.stop()
                demos = Dictionary(uniqueKeysWithValues: Self.demoRoster.map { w, sc in
                    let d = DemoHelmet(); d.scenario = sc; return (w.helmetID, d)
                })
                for id in demos.keys { state(for: id).link = .connected }
            } else {
                demos.removeAll()
                ble.start()
            }
            log(.link, .normal, demoMode ? "데모 모드 시작" : "데모 모드 종료")
        }
    }

    static let staleAfter: TimeInterval = 5
    private static let historyLength = 600   // 10분

    @ObservationIgnored private let ble = BLEClient()
    @ObservationIgnored private var demos: [String: DemoHelmet] = [:]
    @ObservationIgnored private let notifier = AlertNotifier()
    @ObservationIgnored private let defaults = UserDefaults.standard
    @ObservationIgnored private var ticker: Timer?

    init() {
        loadWorkers()
        loadEvents()

        ble.onRadio = { [weak self] r in self?.radio = r }
        ble.onLink = { [weak self] id, l in self?.linkChanged(id, l) }
        ble.onVitals = { [weak self] id, v in self?.receive(id, v) }
        ble.onLinkLost = { [weak self] id in self?.linkLost(id) }
        notifier.onOpen = { [weak self] id in self?.openHelmet(id) }

        notifier.requestPermission()
        ble.start()

        ticker = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.tick() }
        }

        #if DEBUG
        // 개발용: 실행 인자 "-demo" 를 주면 데모 모드로 시작
        if ProcessInfo.processInfo.arguments.contains("-demo") {
            Task { @MainActor in self.demoMode = true }
        }
        #endif
    }

    // MARK: - 명단

    /// 화면에 보이는 작업자 (데모 모드면 데모 작업자)
    var roster: [Worker] { demoMode ? Self.demoRoster.map(\.0) : workers }

    func worker(id: UUID) -> Worker? { roster.first { $0.id == id } }

    func worker(forHelmet id: String) -> Worker? { roster.first { $0.helmetID == id } }

    func state(of w: Worker) -> HelmetState? { w.helmetID.isEmpty ? nil : helmets[w.helmetID] }

    func displayName(forHelmet id: String) -> String { worker(forHelmet: id)?.name ?? "헬멧 \(id) (미등록)" }

    /// 연결됐지만 아직 작업자를 정하지 않은 헬멧
    var unassignedHelmets: [HelmetState] {
        guard !demoMode else { return [] }
        return helmets.values
            .filter { worker(forHelmet: $0.helmetID) == nil && ($0.link == .connected || $0.vitals != nil) }
            .sorted { $0.helmetID < $1.helmetID }
    }

    /// 주변에서 보인 헬멧 번호 (작업자 등록 화면의 선택지)
    var knownHelmetIDs: [String] { helmets.keys.sorted() }

    func addWorker(_ w: Worker) { workers.append(w) }

    func updateWorker(_ w: Worker) {
        guard let i = workers.firstIndex(where: { $0.id == w.id }) else { return }
        workers[i] = w
    }

    func deleteWorker(_ w: Worker) {
        workers.removeAll { $0.id == w.id }
        path.removeAll { $0 == w.id }
    }

    // MARK: - 상태 판단

    func isStale(_ s: HelmetState) -> Bool {
        guard let last = s.lastUpdate else { return true }
        return now.timeIntervalSince(last) > Self.staleAfter
    }

    func isLive(_ s: HelmetState?) -> Bool {
        guard let s else { return false }
        return s.link == .connected && s.vitals != nil && !isStale(s)
    }

    func status(of w: Worker) -> WorkerStatus {
        guard !w.helmetID.isEmpty else { return .noHelmet }
        guard let s = helmets[w.helmetID], let v = s.vitals else { return .offline }
        if isStale(s) { return .signalLost }
        return WorkerStatus(v.level)
    }

    /// 위험한 작업자가 위로 오도록 정렬한 명단
    var sortedRoster: [Worker] {
        roster.sorted {
            let a = status(of: $0), b = status(of: $1)
            return a != b ? a < b : $0.name.localizedCompare($1.name) == .orderedAscending
        }
    }

    /// 관리자 확인이 필요한 경보 (위험 이상, 아직 확인 안 함). 가장 심한 것부터.
    var pendingAcks: [(worker: Worker, vitals: Vitals)] {
        roster.compactMap { w -> (Worker, Vitals)? in
            guard let s = state(of: w), isLive(s), let v = s.vitals, v.level >= .danger, !v.managerAcked
            else { return nil }
            return (w, v)
        }
        .sorted { $0.1.level > $1.1.level }
    }

    // MARK: - 관리자 조치

    func send(_ cmd: HelmetCommand, to w: Worker) {
        guard !w.helmetID.isEmpty else { return }
        let id = w.helmetID
        let ok: Bool
        if let d = demos[id] { d.handle(cmd); ok = true } else { ok = ble.send(cmd, to: id) }
        let level = helmets[id]?.vitals?.level ?? .normal
        if ok {
            log(.manager, level, cmd.title, worker: w.name, helmet: id)
            if let d = demos[id] { receive(id, d.tick()) }   // 바로 반영
        } else {
            log(.link, .caution, "\(cmd.title) 실패", detail: "헬멧과 연결되어 있지 않습니다", worker: w.name, helmet: id)
        }
    }

    func open(_ w: Worker) {
        tab = .workers
        path = [w.id]
    }

    private func openHelmet(_ id: String) {
        if let w = worker(forHelmet: id) { open(w) } else { tab = .workers; path = [] }
    }

    func forgetHelmet(_ id: String) {
        ble.forget(id)
        helmets[id] = nil
    }

    func clearEvents() {
        events.removeAll()
        saveEvents()
    }

    // MARK: - 데모

    static let demoRoster: [(Worker, DemoScenario)] = [
        (Worker(name: "김민수", phone: "", team: "A동 골조", helmetID: "D1"), .normal),
        (Worker(name: "이서준", phone: "", team: "옥상 방수", helmetID: "D2"), .heatExhaustion),
        (Worker(name: "박지훈", phone: "", team: "B동 비계", helmetID: "D3"), .syncope),
        (Worker(name: "최예린", phone: "", team: "전기 배선", helmetID: "D4"), .hyperventilation),
        (Worker(name: "정하늘", phone: "", team: "자재 반입", helmetID: "D5"), .notWorn),
    ]

    func demoScenario(of w: Worker) -> DemoScenario? { demos[w.helmetID]?.scenario }

    func setDemoScenario(_ sc: DemoScenario, for w: Worker) {
        guard let d = demos[w.helmetID] else { return }
        d.scenario = sc
        helmets[w.helmetID]?.history.removeAll()
    }

    func demoWorkerPressedButton(_ w: Worker) {
        guard let d = demos[w.helmetID] else { return }
        d.workerPressedButton()
        receive(w.helmetID, d.tick())
    }

    // MARK: - 수신 처리

    private func state(for id: String) -> HelmetState {
        if let s = helmets[id] { return s }
        let s = HelmetState(helmetID: id)
        helmets[id] = s
        return s
    }

    private func linkChanged(_ id: String, _ l: BLEClient.Link) {
        guard !demoMode else { return }
        let s = state(for: id)
        if l == .connected && s.link != .connected {
            log(.link, .normal, "헬멧 연결됨", worker: displayName(forHelmet: id), helmet: id)
        }
        s.link = l
    }

    private func receive(_ id: String, _ v: Vitals) {
        let s = state(for: id)
        let old = s.vitals
        let date = Date()
        s.vitals = v
        s.lastUpdate = date
        if s.link != .connected { s.link = .connected }
        now = date
        notifier.cancelLinkLost(helmet: id)
        if s.staleReported {
            s.staleReported = false
            log(.link, .normal, "헬멧 신호 복구", worker: displayName(forHelmet: id), helmet: id)
        }

        s.history.append(VitalSample(date: date, coreTemp: v.coreTemp, heartRate: v.heartRate,
                                     respRate: v.respRate, stress: v.stressScore, heatIndex: v.heatIndex))
        if s.history.count > Self.historyLength { s.history.removeFirst(s.history.count - Self.historyLength) }

        detectChanges(id, old: old, new: v)
    }

    private func detectChanges(_ id: String, old: Vitals?, new v: Vitals) {
        let name = displayName(forHelmet: id)
        let oldLevel = old?.level ?? .normal
        let oldCauses = old?.causes ?? []
        let added = AlertCauses(rawValue: v.causes.rawValue & ~oldCauses.rawValue)

        // 1) 경보가 새로 생기거나 더 심해짐
        if v.level > oldLevel || (v.level > .normal && !added.items.isEmpty) {
            let main = added.items.first ?? v.causes.items.first
            let title = "[\(v.level.title)] \(main?.title ?? "경보")"
            log(.alert, v.level, title, detail: v.causes.summary, worker: name, helmet: id)
            notifier.notify(title: "\(name) · \(title)", body: alertBody(v), level: v.level, helmet: id)
        }
        // 경보 중 위치가 처음 잡히면 기록 (위험·비상일 때만 좌표가 온다)
        if v.level >= .danger, let g = v.gps, g.hasLocation, let lat = g.latitude, let lon = g.longitude,
           !((old?.level ?? .normal) >= .danger && old?.gps?.hasLocation == true) {
            log(.alert, v.level, "작업자 위치 확인",
                detail: String(format: "%.5f, %.5f", lat, lon) + (g.hasFix ? "" : " (마지막 위치)"),
                worker: name, helmet: id)
        }
        // 2) 정상 복귀
        if v.level == .normal && oldLevel > .normal {
            log(.recovered, .normal, "정상으로 돌아옴", worker: name, helmet: id)
        }
        // 3) 작업자 응답 흐름
        let wasWaiting = old?.waitingResponse ?? false
        if v.waitingResponse && !wasWaiting {
            log(.worker, v.level, "작업자 버튼 응답 요청 (30초)", worker: name, helmet: id)
        } else if !v.waitingResponse && wasWaiting && !v.causes.contains(.noResponse) {
            log(.worker, v.level, "작업자가 버튼으로 응답함", worker: name, helmet: id)
        }
    }

    private func alertBody(_ v: Vitals) -> String {
        var parts: [String] = []
        if let t = v.coreTemp { parts.append(String(format: "체온 %.1f°C", t)) }
        if let hr = v.heartRate { parts.append("심박 \(hr)") }
        if let r = v.respRate { parts.append("호흡 \(r)/분") }
        parts.append("스트레스 \(v.stressScore)")
        let first = v.causes.items.first?.guidance.first ?? ""
        var body = parts.joined(separator: " · ") + (first.isEmpty ? "" : "\n→ \(first)")
        // 위치는 위험·비상일 때만
        if v.level >= .danger {
            body += v.gps?.hasLocation == true ? "\n📍 위치 확인됨 — 눌러서 지도 보기" : "\n📍 위치 수신 대기 중"
        }
        return body
    }

    private func tick() {
        now = Date()
        if demoMode {
            for (id, d) in demos { receive(id, d.tick()) }
            return
        }
        // 5초 넘게 데이터가 안 오면 신호 끊김
        for s in helmets.values where s.lastUpdate != nil && isStale(s) && !s.staleReported {
            s.staleReported = true
            let name = displayName(forHelmet: s.helmetID)
            log(.link, .danger, "헬멧 신호 끊김", detail: "5초 넘게 데이터가 오지 않습니다", worker: name, helmet: s.helmetID)
            // BLE는 붙어 있는데 데이터만 멈춘 경우 (헬멧 멈춤). 끊긴 경우는 linkLost()가 예약한 알림이 뜬다.
            if s.link == .connected {
                notifier.notify(title: "\(name) · 헬멧 응답 없음",
                                body: "연결은 되어 있지만 데이터가 오지 않습니다. 헬멧을 확인하세요.",
                                level: .danger, helmet: s.helmetID)
            }
        }
    }

    private func linkLost(_ id: String) {
        guard !demoMode else { return }
        let name = displayName(forHelmet: id)
        // 잠깐 끊겼다 붙는 경우는 알리지 않도록 5초 뒤 알림을 예약하고, 다시 데이터가 오면 취소한다
        notifier.scheduleLinkLost(worker: name, helmet: id, after: Self.staleAfter)
        log(.link, .caution, "블루투스 연결 끊김, 재연결 시도", worker: name, helmet: id)
    }

    // MARK: - 저장

    private func log(_ kind: AlertEvent.Kind, _ level: AlertLevel, _ title: String, detail: String = "",
                     worker: String = "", helmet: String = "") {
        events.insert(AlertEvent(kind: kind, level: level, title: title, detail: detail,
                                 workerName: worker, helmetID: helmet), at: 0)
        if events.count > 500 { events.removeLast(events.count - 500) }
        saveEvents()
    }

    private func saveEvents() {
        if let data = try? JSONEncoder().encode(events) { defaults.set(data, forKey: "events.v2") }
    }

    private func loadEvents() {
        if let data = defaults.data(forKey: "events.v2"),
           let list = try? JSONDecoder().decode([AlertEvent].self, from: data) {
            events = list
        }
    }

    private func saveWorkers() {
        if let data = try? JSONEncoder().encode(workers) { defaults.set(data, forKey: "workers.v1") }
    }

    private func loadWorkers() {
        if let data = defaults.data(forKey: "workers.v1"),
           let list = try? JSONDecoder().decode([Worker].self, from: data) {
            workers = list
            return
        }
        // 이전 버전(작업자 1명)에서 옮겨 오기: 기본 이름이 아니면 헬멧 01의 작업자로 등록
        if let name = defaults.string(forKey: "worker.name"), !name.isEmpty, name != "작업자 1" {
            workers = [Worker(name: name, phone: defaults.string(forKey: "worker.phone") ?? "", helmetID: "01")]
        }
    }
}
