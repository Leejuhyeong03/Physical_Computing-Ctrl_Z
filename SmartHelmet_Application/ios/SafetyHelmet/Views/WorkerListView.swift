import SwiftUI

/// 첫 화면: 전체 작업자 현황. 위험한 작업자가 맨 위.
struct WorkerListView: View {
    @Environment(FleetMonitor.self) private var monitor
    @State private var editing: Worker?

    var body: some View {
        @Bindable var m = monitor
        NavigationStack(path: $m.path) {
            List {
                if monitor.radio == .off || monitor.radio == .unauthorized {
                    Label(monitor.radio == .off ? "iPhone 블루투스가 꺼져 있습니다" : "설정 앱에서 블루투스 권한을 켜 주세요",
                          systemImage: "antenna.radiowaves.left.and.right.slash")
                        .foregroundStyle(.red)
                }

                if !monitor.roster.isEmpty {
                    Section { SummaryBar() }
                        .listRowInsets(EdgeInsets())
                        .listRowBackground(Color.clear)
                }

                if monitor.roster.isEmpty {
                    ContentUnavailableView {
                        Label("등록된 작업자가 없습니다", systemImage: "person.3")
                    } description: {
                        Text("오른쪽 위 + 로 작업자를 등록하고 헬멧 번호를 지정하세요.\n헬멧 없이 보려면 설정 → 데모 모드")
                    } actions: {
                        Button("작업자 등록") { editing = Worker(name: "") }
                            .buttonStyle(.borderedProminent)
                    }
                } else {
                    Section("작업자 \(monitor.roster.count)명") {
                        ForEach(monitor.sortedRoster) { w in
                            NavigationLink(value: w.id) { WorkerRow(worker: w) }
                        }
                    }
                }

                let found = monitor.unassignedHelmets
                if !found.isEmpty {
                    Section {
                        ForEach(found) { s in
                            HStack {
                                Image(systemName: "dot.radiowaves.left.and.right").foregroundStyle(.blue)
                                VStack(alignment: .leading) {
                                    Text("헬멧 \(s.helmetID)").fontWeight(.semibold)
                                    Text(s.vitals.map { "\($0.level.title) · \($0.worn ? "착용 중" : "미착용")" } ?? "연결됨")
                                        .font(.caption).foregroundStyle(.secondary)
                                }
                                Spacer()
                                Button("작업자 지정") { editing = Worker(name: "", helmetID: s.helmetID) }
                                    .buttonStyle(.bordered)
                            }
                        }
                    } header: {
                        Text("새로 발견한 헬멧")
                    } footer: {
                        Text("작업자를 지정해야 경보에 이름이 표시됩니다.")
                    }
                }
            }
            .acknowledgeBanner()
            .navigationTitle("작업자 현황")
            .navigationDestination(for: UUID.self) { id in WorkerDetailView(workerID: id) }
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button { editing = Worker(name: "") } label: { Image(systemName: "plus") }
                        .disabled(monitor.demoMode)
                }
            }
            .sheet(item: $editing) { w in WorkerEditView(worker: w, isNew: true) }
        }
    }
}

// MARK: - 상단 요약

private struct SummaryBar: View {
    @Environment(FleetMonitor.self) private var monitor

    var body: some View {
        let statuses = monitor.roster.map { monitor.status(of: $0) }
        let alert = statuses.filter { $0 <= .caution }.count
        HStack(spacing: 8) {
            chip("비상", statuses.filter { $0 == .emergency }.count, AlertLevel.emergency.color)
            chip("위험", statuses.filter { $0 == .danger }.count, AlertLevel.danger.color)
            chip("주의", statuses.filter { $0 == .caution }.count, AlertLevel.caution.color)
            chip("정상", statuses.filter { $0 == .normal }.count, AlertLevel.normal.color)
            chip("끊김", statuses.filter { $0 >= .signalLost && $0 != .normal }.count, .gray)
        }
        .padding(.vertical, 4)
        .accessibilityElement(children: .combine)
        .accessibilityLabel("조치 필요 \(alert)명")
    }

    private func chip(_ title: String, _ n: Int, _ color: Color) -> some View {
        VStack(spacing: 2) {
            Text("\(n)").font(.title2.weight(.bold)).monospacedDigit()
            Text(title).font(.caption.weight(.semibold))
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, 10)
        .foregroundStyle(n > 0 ? .white : .secondary)
        .background(n > 0 ? AnyShapeStyle(color.gradient) : AnyShapeStyle(Color(.secondarySystemGroupedBackground)),
                    in: RoundedRectangle(cornerRadius: 14))
    }
}

// MARK: - 작업자 한 줄

struct WorkerRow: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker

    var body: some View {
        let status = monitor.status(of: worker)
        let state = monitor.state(of: worker)
        let v = status == .offline || status == .noHelmet ? nil : state?.vitals
        let color = status.level?.color ?? .gray

        HStack(spacing: 12) {
            ZStack {
                Circle().fill(color.gradient).frame(width: 44, height: 44)
                Image(systemName: status.level?.symbol ?? "antenna.radiowaves.left.and.right.slash")
                    .foregroundStyle(.white)
                    .symbolEffect(.pulse, isActive: status <= .danger)
            }
            VStack(alignment: .leading, spacing: 3) {
                HStack(spacing: 6) {
                    Text(worker.name).font(.headline)
                    Text(status.title)
                        .font(.caption.weight(.bold))
                        .padding(.horizontal, 6).padding(.vertical, 2)
                        .foregroundStyle(color)
                        .background(color.opacity(0.15), in: Capsule())
                }
                Text(subtitle(status: status, vitals: v))
                    .font(.subheadline)
                    .foregroundStyle(status <= .caution ? color : .secondary)
                    .lineLimit(2)
                Text([worker.team, worker.helmetLabel].filter { !$0.isEmpty }.joined(separator: " · "))
                    .font(.caption).foregroundStyle(.tertiary)
            }
            Spacer(minLength: 4)
            if let v, v.worn || v.waitingResponse {
                VStack(alignment: .trailing, spacing: 3) {
                    if v.waitingResponse {
                        Label("\(v.responseLeft)초", systemImage: "hand.tap.fill")
                            .font(.caption.weight(.bold)).foregroundStyle(.orange)
                    }
                    if let hr = v.heartRate {
                        Label("\(hr)", systemImage: "heart.fill").font(.caption).foregroundStyle(.secondary)
                    }
                    if let t = v.coreTemp {
                        Label(String(format: "%.1f°", t), systemImage: "thermometer.medium")
                            .font(.caption).foregroundStyle(.secondary)
                    }
                }
                .monospacedDigit()
                .labelStyle(.titleAndIcon)
            }
        }
        .padding(.vertical, 4)
    }

    private func subtitle(status: WorkerStatus, vitals v: Vitals?) -> String {
        switch status {
        case .noHelmet: return "헬멧 번호를 지정하세요"
        case .offline: return "헬멧 연결 안 됨"
        case .signalLost: return "신호 끊김 — 마지막: \(v?.causes.items.first?.title ?? v?.level.title ?? "-")"
        default:
            guard let v else { return "" }
            if !v.causes.items.isEmpty { return v.causes.summary }
            return v.flags.contains(.moving) ? "이상 없음 · 작업 중" : "이상 없음"
        }
    }
}
