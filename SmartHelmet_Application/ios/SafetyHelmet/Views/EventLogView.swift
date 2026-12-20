import SwiftUI

struct EventLogView: View {
    @Environment(FleetMonitor.self) private var monitor
    @State private var onlyAlerts = false
    @State private var workerFilter = ""   // 빈 문자열 = 전체
    @State private var confirmClear = false

    var body: some View {
        NavigationStack {
            let list = monitor.events.filter {
                (!onlyAlerts || $0.kind == .alert) && (workerFilter.isEmpty || $0.workerName == workerFilter)
            }
            List {
                if list.isEmpty {
                    ContentUnavailableView("기록 없음", systemImage: "tray")
                }
                ForEach(list) { e in
                    HStack(alignment: .top, spacing: 12) {
                        Image(systemName: icon(e))
                            .foregroundStyle(e.kind == .alert ? e.level.color : .secondary)
                            .frame(width: 24)
                        VStack(alignment: .leading, spacing: 2) {
                            if !e.workerName.isEmpty {
                                Text(e.workerName).font(.caption.weight(.bold)).foregroundStyle(.secondary)
                            }
                            Text(e.title).fontWeight(e.kind == .alert ? .semibold : .regular)
                            if !e.detail.isEmpty {
                                Text(e.detail).font(.footnote).foregroundStyle(.secondary)
                            }
                        }
                        Spacer()
                        Text(e.date, format: .dateTime.month().day().hour().minute().second())
                            .font(.caption.monospacedDigit())
                            .foregroundStyle(.secondary)
                    }
                }
            }
            .acknowledgeBanner()
            .navigationTitle("경보 기록")
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Menu {
                        Toggle("경보만 보기", isOn: $onlyAlerts)
                        Picker("작업자", selection: $workerFilter) {
                            Text("전체 작업자").tag("")
                            ForEach(workerNames, id: \.self) { Text($0).tag($0) }
                        }
                    } label: {
                        Label("필터", systemImage: onlyAlerts || !workerFilter.isEmpty
                              ? "line.3.horizontal.decrease.circle.fill" : "line.3.horizontal.decrease.circle")
                    }
                }
                ToolbarItem(placement: .topBarTrailing) {
                    Button("지우기", role: .destructive) { confirmClear = true }
                        .disabled(monitor.events.isEmpty)
                }
            }
            .confirmationDialog("기록을 모두 지울까요?", isPresented: $confirmClear, titleVisibility: .visible) {
                Button("모두 지우기", role: .destructive) { monitor.clearEvents() }
            }
        }
    }

    private var workerNames: [String] {
        Array(Set(monitor.events.map(\.workerName).filter { !$0.isEmpty })).sorted()
    }

    private func icon(_ e: AlertEvent) -> String {
        switch e.kind {
        case .alert: e.level.symbol
        case .recovered: "checkmark.circle"
        case .worker: "hand.tap"
        case .manager: "person.badge.shield.checkmark"
        case .link: "antenna.radiowaves.left.and.right"
        }
    }
}
