import SwiftUI

@main
struct SafetyHelmetApp: App {
    @State private var monitor = FleetMonitor()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environment(monitor)
        }
    }
}

struct ContentView: View {
    @Environment(FleetMonitor.self) private var monitor

    var body: some View {
        @Bindable var m = monitor
        TabView(selection: $m.tab) {
            Tab("작업자", systemImage: "person.3.fill", value: FleetMonitor.AppTab.workers) { WorkerListView() }
                .badge(monitor.pendingAcks.count)
            Tab("기록", systemImage: "list.bullet.rectangle", value: FleetMonitor.AppTab.log) { EventLogView() }
            Tab("설정", systemImage: "gearshape", value: FleetMonitor.AppTab.settings) { SettingsView() }
        }
    }
}

/// 각 탭의 내비게이션 바 바로 아래에 확인 띠를 고정한다 (내용을 덮지 않고 밀어냄)
struct AcknowledgeBannerModifier: ViewModifier {
    @Environment(FleetMonitor.self) private var monitor

    func body(content: Content) -> some View {
        let pending = monitor.pendingAcks
        content
            .safeAreaInset(edge: .top, spacing: 0) {
                if let top = pending.first {
                    AcknowledgeBanner(worker: top.worker, vitals: top.vitals, others: pending.count - 1)
                        .padding(.vertical, 6)
                        .transition(.move(edge: .top).combined(with: .opacity))
                }
            }
            .animation(.spring(duration: 0.35), value: pending.first?.worker.id)
    }
}

extension View {
    func acknowledgeBanner() -> some View { modifier(AcknowledgeBannerModifier()) }
}

/// 위험 이상 경보가 확인되지 않았을 때 모든 화면 위에 뜨는 띠. 누르면 그 작업자 화면으로.
struct AcknowledgeBanner: View {
    @Environment(FleetMonitor.self) private var monitor
    let worker: Worker
    let vitals: Vitals
    let others: Int
    @State private var pulse = false

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: vitals.level.symbol)
                .font(.title2)
                .symbolEffect(.pulse, isActive: true)
            VStack(alignment: .leading, spacing: 2) {
                Text("\(worker.name) · \(vitals.level.title)" + (others > 0 ? "  외 \(others)명" : ""))
                    .font(.headline)
                Text(vitals.causes.summary)
                    .font(.subheadline)
                    .lineLimit(2)
            }
            Spacer(minLength: 8)
            Button("확인") { monitor.send(.ack, to: worker) }
                .buttonStyle(.borderedProminent)
                .tint(.white)
                .foregroundStyle(vitals.level.color)
                .fontWeight(.bold)
        }
        .foregroundStyle(.white)
        .padding(14)
        .background(vitals.level.color.gradient, in: RoundedRectangle(cornerRadius: 18))
        .shadow(color: vitals.level.color.opacity(pulse ? 0.7 : 0.2), radius: pulse ? 18 : 6)
        .padding(.horizontal, 12)
        .contentShape(Rectangle())
        .onTapGesture { monitor.open(worker) }
        .onAppear {
            withAnimation(.easeInOut(duration: 0.8).repeatForever(autoreverses: true)) { pulse = true }
        }
        .accessibilityElement(children: .combine)
        .accessibilityHint("눌러서 작업자 화면 열기")
    }
}
