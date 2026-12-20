import SwiftUI

/// 작업자 등록·수정
struct WorkerEditView: View {
    @Environment(FleetMonitor.self) private var monitor
    @Environment(\.dismiss) private var dismiss
    @State var worker: Worker
    let isNew: Bool
    @State private var confirmDelete = false

    var body: some View {
        NavigationStack {
            Form {
                Section("작업자") {
                    TextField("이름 (필수)", text: $worker.name)
                    TextField("소속·작업 구역", text: $worker.team)
                    TextField("연락처", text: $worker.phone).keyboardType(.phonePad)
                }

                Section {
                    HStack {
                        Text("헬멧 번호")
                        Spacer()
                        TextField("예: 01", text: $worker.helmetID)
                            .multilineTextAlignment(.trailing)
                            .keyboardType(.numberPad)
                            .frame(maxWidth: 100)
                    }
                    let ids = monitor.knownHelmetIDs
                    if !ids.isEmpty {
                        Picker("주변에서 찾은 헬멧", selection: $worker.helmetID) {
                            Text("선택 안 함").tag("")
                            ForEach(ids, id: \.self) { id in
                                Text(label(for: id)).tag(id)
                            }
                        }
                    }
                    if let other = owner(of: worker.helmetID) {
                        Label("\(other.name) 님이 이미 쓰는 헬멧입니다. 저장하면 \(other.name) 님에게서 해제됩니다.",
                              systemImage: "exclamationmark.triangle.fill")
                            .font(.footnote).foregroundStyle(.orange)
                    }
                } header: {
                    Text("헬멧")
                } footer: {
                    Text("헬멧 BLE 이름 SmartHelmet-01 의 01 이 헬멧 번호입니다. 펌웨어 Config.h 의 HELMET_ID 로 정합니다.")
                }

                Section {
                    TextField("지병·복용약·혈액형 등", text: $worker.note, axis: .vertical)
                        .lineLimit(2...4)
                } header: {
                    Text("응급 참고 사항")
                } footer: {
                    Text("119 신고나 응급 처치 때 참고합니다. 이 iPhone에만 저장됩니다.")
                }

                if !isNew {
                    Section {
                        Button("작업자 삭제", role: .destructive) { confirmDelete = true }
                    }
                }
            }
            .navigationTitle(isNew ? "작업자 등록" : "작업자 수정")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("취소") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    Button("저장") { save() }
                        .disabled(worker.name.trimmingCharacters(in: .whitespaces).isEmpty)
                }
            }
            .confirmationDialog("\(worker.name) 님을 삭제할까요?", isPresented: $confirmDelete, titleVisibility: .visible) {
                Button("삭제", role: .destructive) {
                    monitor.deleteWorker(worker)
                    dismiss()
                }
            }
        }
    }

    private func label(for id: String) -> String {
        var s = "헬멧 \(id)"
        if let w = owner(of: id) { s += " (\(w.name))" }
        else if monitor.worker(forHelmet: id) == nil { s += " (미지정)" }
        return s
    }

    /// 이 헬멧을 쓰는 다른 작업자
    private func owner(of id: String) -> Worker? {
        let n = HelmetID.normalize(id)
        guard !n.isEmpty else { return nil }
        return monitor.workers.first { $0.helmetID == n && $0.id != worker.id }
    }

    private func save() {
        worker.name = worker.name.trimmingCharacters(in: .whitespaces)
        worker.helmetID = HelmetID.normalize(worker.helmetID)
        // 한 헬멧은 한 작업자만
        if let other = owner(of: worker.helmetID) {
            var o = other
            o.helmetID = ""
            monitor.updateWorker(o)
        }
        if isNew { monitor.addWorker(worker) } else { monitor.updateWorker(worker) }
        dismiss()
    }
}
