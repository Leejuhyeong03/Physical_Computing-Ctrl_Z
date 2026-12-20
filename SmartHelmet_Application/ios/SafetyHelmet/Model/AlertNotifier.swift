import UIKit
import UserNotifications

/// 잠금 화면·백그라운드에서도 보이는 로컬 알림 + 앱 안에서는 진동
final class AlertNotifier: NSObject, UNUserNotificationCenterDelegate {
    private let center = UNUserNotificationCenter.current()
    /// 알림을 눌렀을 때 → 해당 헬멧(작업자) 화면 열기
    var onOpen: @MainActor (String) -> Void = { _ in }

    override init() {
        super.init()
        center.delegate = self
    }

    func requestPermission() {
        center.requestAuthorization(options: [.alert, .sound, .badge]) { _, _ in }
    }

    func notify(title: String, body: String, level: AlertLevel, helmet: String) {
        let content = UNMutableNotificationContent()
        content.title = title
        content.body = body
        content.sound = .default
        // 집중 모드를 뚫으려면 Signing & Capabilities 에서 "Time Sensitive Notifications"를 추가해야 한다.
        content.interruptionLevel = level >= .danger ? .timeSensitive : .active
        content.threadIdentifier = "helmet-\(helmet)"
        content.userInfo = ["helmet": helmet]
        let req = UNNotificationRequest(identifier: UUID().uuidString, content: content, trigger: nil)
        center.add(req)

        Task { @MainActor in
            let gen = UINotificationFeedbackGenerator()
            gen.notificationOccurred(level >= .danger ? .error : .warning)
        }
    }

    /// 연결이 끊긴 순간 "5초 뒤 알림"을 예약해 둔다. 앱이 백그라운드에서 멈춰 있어도 iOS가 띄워 준다.
    /// 5초 안에 다시 연결되면 cancelLinkLost()로 취소한다.
    func scheduleLinkLost(worker: String, helmet: String, after seconds: TimeInterval) {
        let content = UNMutableNotificationContent()
        content.title = "\(worker) · 헬멧 신호 끊김"
        content.body = "작업자가 통신 범위를 벗어났거나 헬멧 전원이 꺼졌습니다. 위치를 확인하세요."
        content.sound = .default
        content.interruptionLevel = .timeSensitive
        content.userInfo = ["helmet": helmet]
        let trigger = UNTimeIntervalNotificationTrigger(timeInterval: seconds, repeats: false)
        center.add(UNNotificationRequest(identifier: Self.linkLostID(helmet), content: content, trigger: trigger))
    }

    func cancelLinkLost(helmet: String) {
        center.removePendingNotificationRequests(withIdentifiers: [Self.linkLostID(helmet)])
    }

    private static func linkLostID(_ helmet: String) -> String { "helmet-link-lost-\(helmet)" }

    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
                                withCompletionHandler completionHandler: @escaping () -> Void) {
        let helmet = response.notification.request.content.userInfo["helmet"] as? String
        Task { @MainActor in
            if let helmet { self.onOpen(helmet) }
            completionHandler()
        }
    }

    // 앱이 앞에 떠 있어도 배너·소리를 보여준다
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
                                withCompletionHandler completionHandler: @escaping (UNNotificationPresentationOptions) -> Void) {
        completionHandler([.banner, .sound, .list])
    }
}
