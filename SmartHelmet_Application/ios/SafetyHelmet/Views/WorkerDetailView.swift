import Charts
import MapKit
import SwiftUI

/// 작업자 한 명의 상세 화면: 상태, 조치, 위험 신호 8종, 추이, 위치
struct WorkerDetailView: View {
    @Environment(FleetMonitor.self) private var monitor
    let workerID: UUID
    @State private var editing = false

    var body: some View {
        if let w = monitor.worker(id: workerID) {
            let state = monitor.state(of: w)
            ScrollView {
                VStack(spacing: 16) {
                    LinkBar(worker: w, state: state)
                    if let s = state, let v = s.vitals {
                        let stale = monitor.isStale(s)
                        StatusCard(vitals: v, stale: stale)
                        ActionPanel(worker: w, vitals: v)
                        // 위험·비상이면 위치를 조치 가이드보다 먼저 (바로 출동할 수 있게)
                        if v.level >= .danger, let gps = v.gps { LocationCard(worker: w, level: v.level, gps: gps) }
                        if !v.causes.items.isEmpty { GuidanceCard(causes: v.causes) }
                        HazardCard(vitals: v)
                        TrendCard(history: s.history)
                        if v.level < .danger, let gps = v.gps { LocationCard(worker: w, level: v.level, gps: gps) }
                        PostureCard(worker: w, vitals: v)
                    } else {
                        WaitingCard(worker: w)
                    }
                    WorkerInfoCard(worker: w)
                    if monitor.demoMode { DemoCard(worker: w) }
                }
                .padding()
            }
            .background(Color(.systemGroupedBackground))
            .acknowledgeBanner()
            .navigationTitle(w.name)
            .toolbar {
                if !monitor.demoMode {
                    Button("편집") { editing = true }
                }
            }
            .sheet(isPresented: $editing) { WorkerEditView(worker: w, isNew: false) }
        } else {
            ContentUnavailableView("작업자를 찾을 수 없습니다", systemImage: "person.slash")
        }
    }
}

// MARK: - 연결 상태

private struct LinkBar: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker
    let state: HelmetState?

    var body: some View {
        let live = monitor.isLive(state)
        HStack(spacing: 8) {
            Circle().fill(live ? .green : (state?.link == .connecting ? .orange : .red)).frame(width: 10, height: 10)
            Text(linkText(live)).fontWeight(.semibold)
            Text("· \(worker.helmetLabel)").foregroundStyle(.secondary)
            Spacer()
            if let last = state?.lastUpdate {
                let sec = max(0, Int(monitor.now.timeIntervalSince(last)))
                Text(sec <= 1 ? "실시간" : "\(sec)초 전")
                    .font(.footnote.monospacedDigit())
                    .foregroundStyle(live ? Color.secondary : Color.red)
            }
        }
        .font(.subheadline)
        .padding(.horizontal, 14).padding(.vertical, 10)
        .background(.background, in: Capsule())
    }

    private func linkText(_ live: Bool) -> String {
        if monitor.demoMode { return "데모" }
        if live { return "연결됨" }
        switch state?.link {
        case .connecting: return "연결 중"
        case .connected: return "데이터 없음"
        default: return "연결 안 됨"
        }
    }
}

private struct WaitingCard: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker

    var body: some View {
        VStack(spacing: 14) {
            if worker.helmetID.isEmpty {
                Image(systemName: "questionmark.circle").font(.largeTitle).foregroundStyle(.secondary)
                Text("헬멧이 지정되지 않았습니다.\n'편집'에서 헬멧 번호를 넣어 주세요.")
            } else {
                ProgressView().controlSize(.large)
                Text("헬멧 \(worker.helmetID)(SmartHelmet-\(worker.helmetID))을 찾는 중…")
                Text("헬멧 전원을 켜고 이 iPhone 가까이 두세요.").font(.footnote).foregroundStyle(.tertiary)
            }
        }
        .multilineTextAlignment(.center)
        .foregroundStyle(.secondary)
        .frame(maxWidth: .infinity)
        .padding(32)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }
}

// MARK: - 현재 상태

private struct StatusCard: View {
    let vitals: Vitals
    let stale: Bool

    var body: some View {
        let lv = vitals.level
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .firstTextBaseline) {
                Image(systemName: lv.symbol)
                    .symbolEffect(.pulse, isActive: lv >= .danger)
                Text(lv.title)
                Spacer()
                if vitals.managerAcked {
                    Label("확인함", systemImage: "checkmark.circle.fill")
                        .font(.subheadline.weight(.semibold))
                        .padding(.horizontal, 10).padding(.vertical, 4)
                        .background(.white.opacity(0.25), in: Capsule())
                }
            }
            .font(.system(size: 38, weight: .heavy))

            if vitals.causes.items.isEmpty {
                Text(vitals.worn ? "이상 징후 없음" : "착용 확인 중").font(.title3.weight(.medium))
            } else {
                VStack(alignment: .leading, spacing: 6) {
                    ForEach(vitals.causes.items, id: \.rawValue) { c in
                        Label(c.title, systemImage: c.symbol).font(.title3.weight(.semibold))
                    }
                }
            }

            if vitals.waitingResponse {
                HStack {
                    Image(systemName: "hand.tap.fill")
                    Text("작업자 버튼 응답 대기")
                    Spacer()
                    Text("\(vitals.responseLeft)초").monospacedDigit().fontWeight(.bold)
                }
                .padding(10)
                .background(.white.opacity(0.22), in: RoundedRectangle(cornerRadius: 10))
            }

            if stale {
                Label("신호 끊김 — 마지막으로 받은 값입니다", systemImage: "antenna.radiowaves.left.and.right.slash")
                    .font(.subheadline.weight(.semibold))
            }
        }
        .foregroundStyle(.white)
        .padding(20)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background((stale ? Color.gray : lv.color).gradient, in: RoundedRectangle(cornerRadius: 24))
    }
}

// MARK: - 조치 버튼

private struct ActionPanel: View {
    @Environment(FleetMonitor.self) private var monitor
    @Environment(\.openURL) private var openURL
    let worker: Worker
    let vitals: Vitals
    @State private var confirm119 = false

    var body: some View {
        let latched = vitals.causes.contains(.sos) || vitals.causes.contains(.noResponse)
        let live = monitor.isLive(monitor.state(of: worker))   // 헬멧 명령은 연결돼 있을 때만, 전화는 언제나
        VStack(spacing: 10) {
            HStack(spacing: 10) {
                ActionButton(title: "경보 확인", symbol: "bell.slash.fill", tint: .blue,
                             enabled: live && vitals.level >= .caution && !vitals.managerAcked) {
                    monitor.send(.ack, to: worker)
                }
                ActionButton(title: "작업자 호출", symbol: "iphone.radiowaves.left.and.right", tint: .indigo,
                             enabled: live && !vitals.waitingResponse) { monitor.send(.call, to: worker) }
                ActionButton(title: "경보 해제", symbol: "xmark.shield.fill", tint: .gray,
                             enabled: live && latched) { monitor.send(.clear, to: worker) }
            }
            HStack(spacing: 10) {
                ActionButton(title: "작업자 전화", symbol: "phone.fill", tint: .green,
                             enabled: !worker.phone.isEmpty) { call(worker.phone) }
                ActionButton(title: "119 신고", symbol: "cross.case.fill", tint: .red, enabled: true) {
                    confirm119 = true
                }
            }
        }
        .confirmationDialog("119에 전화할까요?", isPresented: $confirm119, titleVisibility: .visible) {
            Button("119 전화 걸기", role: .destructive) { call("119") }
        } message: {
            Text("작업자 \(worker.name) · \(vitals.causes.summary.isEmpty ? vitals.level.title : vitals.causes.summary)")
        }
    }

    private func call(_ number: String) {
        let digits = number.filter { $0.isNumber || $0 == "+" }
        if let url = URL(string: "tel:\(digits)") { openURL(url) }
    }
}

private struct ActionButton: View {
    let title: String
    let symbol: String
    let tint: Color
    let enabled: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 6) {
                Image(systemName: symbol).font(.title3)
                Text(title).font(.footnote.weight(.semibold))
            }
            .frame(maxWidth: .infinity, minHeight: 58)
        }
        .buttonStyle(.bordered)
        .tint(tint)
        .disabled(!enabled)
    }
}

// MARK: - 조치 가이드

private struct GuidanceCard: View {
    let causes: AlertCauses

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("조치 가이드", systemImage: "list.clipboard.fill").font(.headline)
            ForEach(causes.items, id: \.rawValue) { c in
                VStack(alignment: .leading, spacing: 4) {
                    Text(c.title).font(.subheadline.weight(.bold)).foregroundStyle(c.level.color)
                    ForEach(Array(c.guidance.enumerated()), id: \.offset) { i, step in
                        HStack(alignment: .top, spacing: 6) {
                            Text("\(i + 1).").monospacedDigit().foregroundStyle(.secondary)
                            Text(step)
                        }
                        .font(.subheadline)
                    }
                }
            }
            Text("센서 기반 위험 징후 알림이며 의학적 진단이 아닙니다.")
                .font(.caption).foregroundStyle(.tertiary)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }
}

// MARK: - 위험 신호 8종

private struct HazardCard: View {
    let vitals: Vitals
    @State private var info: Hazard?
    private let cols = [GridItem(.flexible(), spacing: 10), GridItem(.flexible(), spacing: 10)]

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Label("위험 신호 8종", systemImage: "waveform.path.ecg.rectangle.fill").font(.headline)
                Spacer()
                Text("눌러서 판단 기준 보기").font(.caption).foregroundStyle(.tertiary)
            }
            LazyVGrid(columns: cols, spacing: 10) {
                ForEach(Hazard.allCases) { h in
                    Button { info = h } label: { HazardTile(hazard: h, vitals: vitals) }
                        .buttonStyle(.plain)
                }
            }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
        .alert(info.map { "\($0.rawValue). \($0.title)" } ?? "", isPresented: Binding(
            get: { info != nil }, set: { if !$0 { info = nil } })) {
            Button("닫기", role: .cancel) {}
        } message: {
            if let h = info { Text("\(h.criteria)\n\n센서: \(h.sensor)") }
        }
    }
}

private struct HazardTile: View {
    let hazard: Hazard
    let vitals: Vitals

    var body: some View {
        let lv = hazard.level(in: vitals.causes)
        let (value, available) = reading
        let color: Color = lv > .normal ? lv.color : (available ? AlertLevel.normal.color : .gray)
        HStack(spacing: 10) {
            Image(systemName: hazard.symbol)
                .font(.title3)
                .foregroundStyle(color)
                .frame(width: 28)
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 4) {
                    Text(hazard.title).font(.subheadline.weight(.semibold)).lineLimit(1)
                    Spacer(minLength: 0)
                    Text(lv > .normal ? lv.title : (available ? "정상" : "—"))
                        .font(.caption.weight(.bold))
                        .foregroundStyle(color)
                }
                Text(value).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                    .monospacedDigit()
            }
        }
        .padding(10)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(lv > .normal ? color.opacity(0.12) : Color(.secondarySystemGroupedBackground),
                    in: RoundedRectangle(cornerRadius: 12))
        .overlay {
            if lv >= .danger { RoundedRectangle(cornerRadius: 12).strokeBorder(color, lineWidth: 2) }
        }
    }

    /// (표시 값, 측정 가능 여부)
    private var reading: (String, Bool) {
        let v = vitals
        let temp = v.coreTemp.map { String(format: "체온 %.1f°C", $0) }
        let hr = v.heartRate.map { "심박 \($0)" }
        switch hazard {
        case .heatExhaustion:
            if let temp { return ([temp, hr].compactMap { $0 }.joined(separator: " · "), true) }
            return (hr.map { "\($0) (체온 센서 없음)" } ?? "체온·심박 없음", hr != nil)
        case .heatStroke:
            return (temp ?? "체온 센서 없음", temp != nil)
        case .heartRate:
            return (v.heartRate.map { "\($0) bpm" } ?? (v.worn ? "이마 접촉 안 됨" : "미착용"), v.heartRate != nil)
        case .hyperventilation:
            guard let r = v.respRate else { return ("호흡 측정 안 됨", false) }
            return (v.flags.contains(.moving) ? "\(r)회/분 (활동 중 제외)" : "\(r)회/분", true)
        case .stress:
            return ("점수 \(v.stressScore) · GSR \(v.gsrScore)", v.worn)
        case .alcohol:
            return (v.flags.contains(.mq3Ready) ? "MQ-3 \(v.alcoholRaw)" : "센서 예열 중", v.flags.contains(.mq3Ready))
        case .wear:
            return ((v.worn ? "착용 중" : "미착용") + (v.distanceMm.map { " · \($0)mm" } ?? ""), true)
        case .consciousness:
            guard let p = v.posture else { return ("자세 정보 없음", false) }
            guard p.calibrated else { return ("기준 자세 보정 필요", false) }
            let still = v.flags.contains(.moving) ? "활동 중" : "정지 \(p.stillSeconds)초"
            return ("\(p.text) \(p.tiltDeg.map { "\($0)°" } ?? "") · \(still)", true)
        }
    }
}

// MARK: - 추이 (최근 10분)

struct TrendCard: View {
    let history: [VitalSample]
    @State private var metric: Metric = .heartRate

    struct Threshold: Identifiable { let value: Double; let label: String; let level: AlertLevel; var id: Double { value } }
    struct Point: Identifiable { let date: Date; let value: Double; var id: Date { date } }

    enum Metric: String, CaseIterable, Identifiable {
        case heartRate = "심박", coreTemp = "체온", respRate = "호흡", stress = "스트레스"
        var id: String { rawValue }

        var unit: String {
            switch self {
            case .coreTemp: "°C"
            case .heartRate: "bpm"
            case .respRate: "회/분"
            case .stress: "점"
            }
        }

        /// 판단 기준선 (펌웨어 Config.h 와 같은 값)
        var thresholds: [Threshold] {
            switch self {
            case .coreTemp: [.init(value: 38.0, label: "열탈진 38.0", level: .caution),
                             .init(value: 39.0, label: "열사병 39.0", level: .danger)]
            case .heartRate: [.init(value: 110, label: "주의 110", level: .caution),
                              .init(value: 140, label: "위험 140", level: .danger)]
            case .respRate: [.init(value: 20, label: "주의 20", level: .caution),
                             .init(value: 24, label: "위험 24", level: .danger)]
            case .stress: [.init(value: 40, label: "주의 40", level: .caution),
                           .init(value: 70, label: "위험 70", level: .danger)]
            }
        }

        func value(_ s: VitalSample) -> Double? {
            switch self {
            case .coreTemp: s.coreTemp
            case .heartRate: s.heartRate.map(Double.init)
            case .respRate: s.respRate.map(Double.init)
            case .stress: Double(s.stress)
            }
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Label("최근 10분 추이", systemImage: "chart.xyaxis.line").font(.headline)
            Picker("항목", selection: $metric) {
                ForEach(Metric.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented)

            let points = history.compactMap { s in metric.value(s).map { Point(date: s.date, value: $0) } }
            if points.count < 2 {
                Text("데이터 모으는 중…").font(.subheadline).foregroundStyle(.secondary)
                    .frame(maxWidth: .infinity, minHeight: 160)
            } else {
                if let last = points.last, let lo = points.map(\.value).min(), let hi = points.map(\.value).max() {
                    HStack(alignment: .firstTextBaseline, spacing: 4) {
                        Text(format(last.value)).font(.system(size: 28, weight: .bold, design: .rounded))
                        Text(metric.unit).foregroundStyle(.secondary)
                        Spacer()
                        Text("최저 \(format(lo)) · 최고 \(format(hi))").font(.caption).foregroundStyle(.secondary)
                    }
                }
                Chart {
                    ForEach(metric.thresholds) { t in
                        RuleMark(y: .value("기준", t.value))
                            .foregroundStyle(t.level.color.opacity(0.7))
                            .lineStyle(StrokeStyle(lineWidth: 1, dash: [5, 4]))
                            .annotation(position: .top, alignment: .leading) {
                                Text(t.label).font(.caption2).foregroundStyle(t.level.color)
                            }
                    }
                    ForEach(points) { p in
                        LineMark(x: .value("시간", p.date), y: .value(metric.rawValue, p.value))
                            .interpolationMethod(.monotone)
                            .foregroundStyle(.blue)
                    }
                }
                .chartYScale(domain: domain(points.map(\.value)))
                .chartXAxis {
                    AxisMarks(values: .stride(by: .minute, count: 2)) {
                        AxisGridLine()
                        AxisValueLabel(format: .dateTime.hour().minute())
                    }
                }
                .frame(height: 180)
            }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }

    private func format(_ v: Double) -> String {
        metric == .coreTemp ? String(format: "%.1f", v) : String(Int(v.rounded()))
    }

    /// 기준선이 함께 보이도록 y축 범위를 잡는다
    private func domain(_ values: [Double]) -> ClosedRange<Double> {
        let all = values + metric.thresholds.map(\.value)
        let lo = all.min() ?? 0, hi = all.max() ?? 1
        let pad = max((hi - lo) * 0.1, metric == .coreTemp ? 0.3 : 2)
        return (lo - pad)...(hi + pad)
    }
}

// MARK: - 작업자 위치 (헬멧 GPS) — 위험·비상 경보일 때만

private struct LocationCard: View {
    @Environment(\.openURL) private var openURL
    let worker: Worker
    let level: AlertLevel
    let gps: GPSInfo

    var body: some View {
        if level >= .danger { alertLocation } else { privateNotice }
    }

    /// 위험·비상: 지도와 좌표
    private var alertLocation: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Label("작업자 위치 (\(level.title))", systemImage: "location.fill").font(.headline)
                Spacer()
                Text(gps.statusText)
                    .font(.footnote.weight(.semibold))
                    .foregroundStyle(gps.hasLocation ? (gps.hasFix ? .green : .orange) : .red)
            }

            if gps.hasLocation, let lat = gps.latitude, let lon = gps.longitude {
                let coord = CLLocationCoordinate2D(latitude: lat, longitude: lon)
                Map(initialPosition: .region(MKCoordinateRegion(center: coord, latitudinalMeters: 300, longitudinalMeters: 300))) {
                    Marker(worker.name, systemImage: "person.fill", coordinate: coord).tint(level.color)
                }
                .id("\(Int(lat * 1e3)),\(Int(lon * 1e3))")   // 많이 움직이면 지도 중심을 다시 잡음
                .frame(height: 200)
                .clipShape(RoundedRectangle(cornerRadius: 14))
                .allowsHitTesting(false)

                HStack {
                    Text(String(format: "%.5f, %.5f", lat, lon))
                        .font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                        .textSelection(.enabled)
                    Spacer()
                    Button {
                        let name = worker.name.addingPercentEncoding(withAllowedCharacters: .urlQueryAllowed) ?? ""
                        if let url = URL(string: "http://maps.apple.com/?daddr=\(lat),\(lon)&q=\(name)") { openURL(url) }
                    } label: {
                        Label("길찾기", systemImage: "arrow.triangle.turn.up.right.diamond.fill")
                    }
                    .buttonStyle(.borderedProminent)
                    .tint(level.color)
                }
                if !gps.hasFix {
                    Text("지금은 위성 신호가 끊겨 마지막으로 잡힌 위치입니다 (실내·지하일 수 있음).")
                        .font(.caption).foregroundStyle(.orange)
                }
            } else {
                Text(gps.dataFlowing
                     ? "헬멧 GPS가 아직 위성을 잡지 못해 위치를 알 수 없습니다. 전화·호출로 위치를 확인하세요."
                     : "헬멧 GPS 모듈에서 데이터가 오지 않습니다. 전화·호출로 위치를 확인하세요.")
                    .font(.subheadline).foregroundStyle(.secondary)
            }

            Label(gps.satellites.map { "위성 \($0)개" } ?? "위성 —", systemImage: "antenna.radiowaves.left.and.right")
                .font(.caption).foregroundStyle(.secondary)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
        .overlay { RoundedRectangle(cornerRadius: 20).strokeBorder(level.color, lineWidth: 2) }
    }

    /// 평소: 위치는 숨기고 GPS 준비 상태만
    private var privateNotice: some View {
        HStack(spacing: 12) {
            Image(systemName: "location.slash.fill").font(.title3).foregroundStyle(.secondary)
            VStack(alignment: .leading, spacing: 2) {
                Text("위치 비공개").font(.subheadline.weight(.semibold))
                Text("위험·비상 경보가 나면 작업자 위치가 자동으로 표시됩니다.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            Spacer()
            Text(gps.hasFix ? "GPS 준비됨" : (gps.dataFlowing ? "위성 찾는 중" : "GPS 없음"))
                .font(.caption.weight(.semibold))
                .foregroundStyle(gps.hasFix ? .green : .orange)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }
}

// MARK: - 자세 보정

private struct PostureCard: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker
    let vitals: Vitals

    var body: some View {
        let p = vitals.posture
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Label("자세 (실신 감지)", systemImage: "figure.stand").font(.headline)
                Spacer()
                Text(p.map { $0.calibrated ? "\($0.text) · \($0.tiltDeg.map { "\($0)°" } ?? "—")" : "보정 필요" } ?? "—")
                    .font(.subheadline.weight(.semibold))
                    .foregroundStyle(p?.calibrated == true ? Color.secondary : Color.orange)
            }
            Button {
                monitor.send(.calibrate, to: worker)
            } label: {
                Label("기준 자세 보정", systemImage: "scope").frame(maxWidth: .infinity)
            }
            .buttonStyle(.bordered)
            .disabled(!monitor.isLive(monitor.state(of: worker)))
            Text("작업자가 헬멧을 쓰고 똑바로 선 채 가만히 있을 때 누르세요. 3초 동안 움직이지 않으면 저장됩니다.")
                .font(.caption).foregroundStyle(.secondary)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }
}

// MARK: - 작업자 정보

private struct WorkerInfoCard: View {
    let worker: Worker

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Label("작업자 정보", systemImage: "person.text.rectangle").font(.headline)
            row("소속·구역", worker.team)
            row("연락처", worker.phone)
            row("헬멧", worker.helmetID.isEmpty ? "" : "SmartHelmet-\(worker.helmetID)")
            if !worker.note.isEmpty { row("응급 참고", worker.note) }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }

    private func row(_ k: String, _ v: String) -> some View {
        HStack(alignment: .top) {
            Text(k).foregroundStyle(.secondary).frame(width: 80, alignment: .leading)
            Text(v.isEmpty ? "—" : v)
        }
        .font(.subheadline)
    }
}

// MARK: - 데모 조작

private struct DemoCard: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Label("데모 조작", systemImage: "theatermasks").font(.headline)
            Picker("상황", selection: Binding(
                get: { monitor.demoScenario(of: worker) ?? .normal },
                set: { monitor.setDemoScenario($0, for: worker) })) {
                ForEach(DemoScenario.allCases) { Text($0.rawValue).tag($0) }
            }
            Button {
                monitor.demoWorkerPressedButton(worker)
            } label: {
                Label("작업자가 헬멧 버튼 누르기", systemImage: "hand.tap")
            }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.background, in: RoundedRectangle(cornerRadius: 20))
    }
}
