import CoreBluetooth
import Foundation

/// 주변의 헬멧 여러 대와 동시에 BLE 연결을 유지한다.
/// - 헬멧은 광고 이름 "SmartHelmet-NN"의 NN(헬멧 번호)으로 구분한다.
/// - 보이는 헬멧은 모두 연결하고, 끊기면 자동으로 다시 연결한다 (범위에 들어오는 순간 붙는다).
/// - 앱이 백그라운드·잠금 상태여도 iOS가 깨워 주므로 경보를 계속 받는다 (bluetooth-central).
@MainActor
final class BLEClient: NSObject {
    enum Radio: Equatable { case unknown, off, unauthorized, on }
    enum Link: Equatable { case connecting, connected, disconnected }

    var onRadio: (Radio) -> Void = { _ in }
    var onLink: (String, Link) -> Void = { _, _ in }
    var onVitals: (String, Vitals) -> Void = { _, _ in }
    var onLinkLost: (String) -> Void = { _ in }

    private var central: CBCentralManager!
    private var peripherals: [UUID: CBPeripheral] = [:]
    private var commandChars: [UUID: CBCharacteristic] = [:]
    /// 기기 UUID → 헬멧 번호 (iOS가 기기를 기억하는 UUID와 헬멧 번호를 이어 둔다)
    private var helmetOf: [UUID: String] = [:] {
        didSet { saveMap() }
    }
    private var running = false
    private let mapKey = "helmet.map"

    private(set) var radio: Radio = .unknown {
        didSet { if radio != oldValue { onRadio(radio) } }
    }

    override init() {
        super.init()
        loadMap()
        central = CBCentralManager(
            delegate: self, queue: .main,
            options: [CBCentralManagerOptionRestoreIdentifierKey: "SafetyHelmet.central"])
    }

    func start() {
        running = true
        if central.state == .poweredOn { connectKnownAndScan() }
    }

    func stop() {
        running = false
        central.stopScan()
        for p in peripherals.values { central.cancelPeripheralConnection(p) }
    }

    func link(of helmetID: String) -> Link {
        guard let p = peripheral(for: helmetID) else { return .disconnected }
        switch p.state {
        case .connected: return .connected
        case .connecting: return .connecting
        default: return .disconnected
        }
    }

    /// 헬멧 기록을 잊는다 (헬멧을 교체하거나 번호를 바꿨을 때)
    func forget(_ helmetID: String) {
        for (uuid, id) in helmetOf where id == helmetID {
            if let p = peripherals[uuid] { central.cancelPeripheralConnection(p) }
            peripherals[uuid] = nil
            commandChars[uuid] = nil
            helmetOf[uuid] = nil
        }
    }

    @discardableResult
    func send(_ command: HelmetCommand, to helmetID: String) -> Bool {
        guard let p = peripheral(for: helmetID), p.state == .connected, let c = commandChars[p.identifier]
        else { return false }
        p.writeValue(Data([command.rawValue]), for: c, type: .withResponse)
        return true
    }

    // MARK: - 내부

    private func peripheral(for helmetID: String) -> CBPeripheral? {
        peripherals.first { helmetOf[$0.key] == helmetID }?.value
    }

    private func connectKnownAndScan() {
        guard running, central.state == .poweredOn else { return }
        // 전에 연결했던 헬멧은 바로 연결 예약 (범위에 들어오는 순간 연결된다)
        let known = central.retrievePeripherals(withIdentifiers: Array(helmetOf.keys))
        for p in known where p.state == .disconnected { connect(p) }
        // 새 헬멧을 찾기 위해 계속 스캔한다
        central.scanForPeripherals(withServices: [HelmetUUID.service])
    }

    private func connect(_ p: CBPeripheral) {
        peripherals[p.identifier] = p
        p.delegate = self
        central.connect(p)
        if let id = helmetOf[p.identifier] { onLink(id, .connecting) }
    }

    private func saveMap() {
        let dict = Dictionary(uniqueKeysWithValues: helmetOf.map { ($0.key.uuidString, $0.value) })
        UserDefaults.standard.set(dict, forKey: mapKey)
    }

    private func loadMap() {
        let dict = UserDefaults.standard.dictionary(forKey: mapKey) as? [String: String] ?? [:]
        helmetOf = Dictionary(uniqueKeysWithValues: dict.compactMap { k, v in UUID(uuidString: k).map { ($0, v) } })
    }

    /// 같은 번호의 헬멧이 다른 기기 UUID로 보이면 (헬멧 교체) 옛 기록을 지운다
    private func assign(_ id: String, to uuid: UUID) {
        guard helmetOf[uuid] != id else { return }
        for (other, otherID) in helmetOf where otherID == id && other != uuid {
            if let p = peripherals[other] { central.cancelPeripheralConnection(p) }
            peripherals[other] = nil
            commandChars[other] = nil
            helmetOf[other] = nil
        }
        helmetOf[uuid] = id
    }
}

// MARK: - CBCentralManagerDelegate

extension BLEClient: CBCentralManagerDelegate {
    nonisolated func centralManagerDidUpdateState(_ central: CBCentralManager) {
        MainActor.assumeIsolated {
            switch central.state {
            case .poweredOn: radio = .on; connectKnownAndScan()
            case .poweredOff: radio = .off
            case .unauthorized: radio = .unauthorized
            default: radio = .unknown
            }
        }
    }

    nonisolated func centralManager(_ central: CBCentralManager, willRestoreState dict: [String: Any]) {
        MainActor.assumeIsolated {
            running = true
            for p in dict[CBCentralManagerRestoredStatePeripheralsKey] as? [CBPeripheral] ?? [] {
                peripherals[p.identifier] = p
                p.delegate = self
            }
        }
    }

    nonisolated func centralManager(_ central: CBCentralManager, didDiscover p: CBPeripheral,
                                    advertisementData: [String: Any], rssi RSSI: NSNumber) {
        MainActor.assumeIsolated {
            let advName = advertisementData[CBAdvertisementDataLocalNameKey] as? String
            if let id = HelmetID.from(name: advName ?? p.name) { assign(id, to: p.identifier) }
            if let cur = peripherals[p.identifier], cur.state == .connected || cur.state == .connecting { return }
            connect(p)
        }
    }

    nonisolated func centralManager(_ central: CBCentralManager, didConnect p: CBPeripheral) {
        MainActor.assumeIsolated {
            if let id = helmetOf[p.identifier] ?? HelmetID.from(name: p.name) {
                assign(id, to: p.identifier)
                onLink(id, .connected)
            }
            p.discoverServices([HelmetUUID.service])
        }
    }

    nonisolated func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral,
                                    error: Error?) {
        MainActor.assumeIsolated {
            guard running else { return }
            central.connect(p)   // 다시 예약
        }
    }

    nonisolated func centralManager(_ central: CBCentralManager, didDisconnectPeripheral p: CBPeripheral,
                                    error: Error?) {
        MainActor.assumeIsolated {
            commandChars[p.identifier] = nil
            guard peripherals[p.identifier] != nil else { return }   // forget() 한 헬멧
            let id = helmetOf[p.identifier]
            if let id { onLink(id, .disconnected) }
            guard running else { return }
            if let id { onLinkLost(id) }
            central.connect(p)   // 범위에 다시 들어오면 자동 연결
            if let id { onLink(id, .connecting) }
        }
    }
}

// MARK: - CBPeripheralDelegate

extension BLEClient: CBPeripheralDelegate {
    nonisolated func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        MainActor.assumeIsolated {
            guard let svc = p.services?.first(where: { $0.uuid == HelmetUUID.service }) else { return }
            p.discoverCharacteristics([HelmetUUID.vitals, HelmetUUID.command], for: svc)
        }
    }

    nonisolated func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor service: CBService,
                                error: Error?) {
        MainActor.assumeIsolated {
            for c in service.characteristics ?? [] {
                if c.uuid == HelmetUUID.vitals {
                    p.setNotifyValue(true, for: c)
                    p.readValue(for: c)
                } else if c.uuid == HelmetUUID.command {
                    commandChars[p.identifier] = c
                }
            }
        }
    }

    nonisolated func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        MainActor.assumeIsolated {
            guard c.uuid == HelmetUUID.vitals, let data = c.value, let v = Vitals(data: data) else { return }
            // v4 헬멧은 패킷에 번호가 들어 있다. 이름보다 이쪽을 믿는다.
            if let n = v.helmetID {
                let id = String(format: "%02d", n)
                if helmetOf[p.identifier] != id {
                    assign(id, to: p.identifier)
                    onLink(id, .connected)
                }
            }
            guard let id = helmetOf[p.identifier] else { return }
            onVitals(id, v)
        }
    }
}
