import SwiftUI

struct SettingsView: View {
    @Environment(FleetMonitor.self) private var monitor
    @State private var editing: Worker?
    @State private var adding = false

    var body: some View {
        @Bindable var m = monitor
        NavigationStack {
            Form {
                Section {
                    ForEach(monitor.workers) { w in
                        Button { editing = w } label: {
                            HStack {
                                VStack(alignment: .leading) {
                                    Text(w.name).foregroundStyle(.primary)
                                    if !w.team.isEmpty { Text(w.team).font(.caption).foregroundStyle(.secondary) }
                                }
                                Spacer()
                                Text(w.helmetLabel).font(.subheadline).foregroundStyle(.secondary)
                            }
                        }
                    }
                    .onDelete { idx in idx.map { monitor.workers[$0] }.forEach(monitor.deleteWorker) }
                    Button { adding = true } label: { Label("작업자 등록", systemImage: "person.badge.plus") }
                } header: {
                    Text("작업자 관리 (\(monitor.workers.count)명)")
                } footer: {
                    Text("헬멧 번호로 작업자와 헬멧을 짝짓습니다. 왼쪽으로 밀어서 삭제.")
                }
                .disabled(monitor.demoMode)

                Section {
                    LabeledContent("블루투스", value: radioText)
                    if monitor.helmets.isEmpty {
                        Text("주변에서 찾은 헬멧이 없습니다").foregroundStyle(.secondary)
                    }
                    ForEach(monitor.knownHelmetIDs, id: \.self) { id in
                        if let s = monitor.helmets[id] {
                            HStack {
                                Circle().fill(monitor.isLive(s) ? .green : .gray).frame(width: 8, height: 8)
                                Text("헬멧 \(id)")
                                Spacer()
                                Text(monitor.worker(forHelmet: id)?.name ?? "미지정").foregroundStyle(.secondary)
                            }
                            .swipeActions {
                                if !monitor.demoMode {
                                    Button("잊기", role: .destructive) { monitor.forgetHelmet(id) }
                                }
                            }
                        }
                    }
                } header: {
                    Text("헬멧 연결")
                } footer: {
                    Text("주변의 헬멧을 자동으로 찾아 모두 연결하고, 끊기면 범위에 들어오는 순간 다시 연결합니다. 헬멧을 교체했으면 왼쪽으로 밀어 '잊기'.")
                }

                Section {
                    Toggle("데모 모드", isOn: $m.demoMode)
                } header: {
                    Text("데모")
                } footer: {
                    Text("헬멧 없이 가짜 작업자 5명으로 화면과 알림을 시험합니다. 작업자 화면 아래에서 상황을 바꿀 수 있습니다.")
                }

                Section("판단 기준 (헬멧 펌웨어)") {
                    ForEach(Hazard.allCases) { h in
                        criteria("\(h.rawValue). \(h.title)", h.criteria, h.symbol)
                    }
                    criteria("작업자 응답", "위험 이상 경보·관리자 호출 후 30초 안에 헬멧 버튼, 없으면 비상", "hand.tap.fill")
                    criteria("SOS", "헬멧 버튼 2초 길게 → 비상", "exclamationmark.bubble.fill")
                }
            }
            .acknowledgeBanner()
            .navigationTitle("설정")
            .sheet(item: $editing) { w in WorkerEditView(worker: w, isNew: false) }
            .sheet(isPresented: $adding) { WorkerEditView(worker: Worker(name: ""), isNew: true) }
        }
    }

    private var radioText: String {
        switch monitor.radio {
        case .on: "켜짐"
        case .off: "꺼짐"
        case .unauthorized: "권한 없음"
        case .unknown: "확인 중"
        }
    }

    private func criteria(_ title: String, _ text: String, _ symbol: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: symbol).foregroundStyle(.secondary).frame(width: 24)
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.subheadline.weight(.semibold))
                Text(text).font(.footnote).foregroundStyle(.secondary)
            }
        }
    }
}
