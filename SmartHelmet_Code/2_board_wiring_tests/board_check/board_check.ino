// =====================================================================
//  ESP32-C3 Super Mini 보드 자체 점검 (배선 없이 USB만 꽂고 실행)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled
//  시리얼 모니터: 115200 baud
//
//  확인하는 것
//   1) 칩 정보 (칩 종류, 플래시 용량, 메모리)
//   2) 보드 파란 LED (GPIO8) 깜빡임
//   3) BOOT 버튼 (GPIO9) 누름 감지
//   4) 칩 내부 온도
//   5) Wi-Fi 안테나 (주변 Wi-Fi 검색) → 나중에 관리자 알림에 필요
// =====================================================================

#include <WiFi.h>

#define PIN_LED   8    // 보드 파란 LED (LOW = 켜짐)
#define PIN_BOOT  9    // BOOT 버튼 (누르면 LOW)

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n===== ESP32-C3 보드 자체 점검 =====");

  // 1) 칩 정보
  Serial.println("[1] 칩 정보");
  Serial.printf("    칩: %s (rev %d), CPU %lu MHz\n",
                ESP.getChipModel(), ESP.getChipRevision(), (unsigned long)ESP.getCpuFreqMHz());
  Serial.printf("    플래시: %lu MB, 남은 메모리: %lu KB\n",
                (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)),
                (unsigned long)(ESP.getFreeHeap() / 1024));
  WiFi.mode(WIFI_STA);
  Serial.printf("    MAC: %s\n", WiFi.macAddress().c_str());

  // 2) LED
  pinMode(PIN_LED, OUTPUT);
  Serial.println("[2] 파란 LED 5번 깜빡임 → 눈으로 확인");
  for (int i = 0; i < 5; i++) {
    digitalWrite(PIN_LED, LOW);  delay(200);   // 켜짐
    digitalWrite(PIN_LED, HIGH); delay(200);   // 꺼짐
  }

  // 4) 내부 온도
  Serial.printf("[4] 칩 내부 온도: %.1f°C (실내 온도보다 10~20도 높으면 정상)\n", temperatureRead());

  // 5) Wi-Fi 검색
  Serial.println("[5] 주변 Wi-Fi 검색 중 (몇 초 걸림)...");
  int n = WiFi.scanNetworks();
  if (n <= 0) Serial.println("    ! 하나도 없음: 안테나 문제이거나 주변에 Wi-Fi가 없음");
  else {
    Serial.printf("    %d개 발견 → 안테나 정상\n", n);
    for (int i = 0; i < n && i < 5; i++)
      Serial.printf("    - %s (%d dBm)\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i));
  }
  WiFi.scanDelete();

  pinMode(PIN_BOOT, INPUT_PULLUP);
  Serial.println("\n[3] BOOT 버튼을 눌러 보세요 (누르는 동안 LED가 켜짐)");
  Serial.println("    1초마다 상태 출력. 다 확인되면 보드 정상.");
}

void loop() {
  static uint32_t last = 0;
  static bool wasPressed = false;
  bool pressed = digitalRead(PIN_BOOT) == LOW;
  digitalWrite(PIN_LED, pressed ? LOW : HIGH);
  if (pressed && !wasPressed) Serial.println("    → BOOT 버튼 눌림 감지 ✔");
  wasPressed = pressed;

  if (millis() - last >= 1000) {
    last = millis();
    Serial.printf("    살아 있음 %lu초 | 내부 온도 %.1f°C | 버튼 %s\n",
                  (unsigned long)(millis() / 1000), temperatureRead(), pressed ? "누름" : "-");
  }
}
