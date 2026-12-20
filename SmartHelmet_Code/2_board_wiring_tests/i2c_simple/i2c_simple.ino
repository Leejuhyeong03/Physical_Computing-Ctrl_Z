// =====================================================================
//  I2C 간단 테스트 (ESP32-C3 Super Mini)
//  I2C를 부팅과 상관없는 핀으로 옮겨서 테스트: SDA = GPIO6, SCL = GPIO5
//  (8·9번 핀은 켜질 때 상태에 따라 보드가 업로드 대기 모드로 멈출 수 있음)
//
//  배선 변경 (설계도 v2 기준)
//   - 기존 점퍼 i27→j18, i26→j19 는 뺀다
//   - 새 점퍼: i29 (보드 6번 핀 줄) → j18 (SDA 묶음)
//              i30 (보드 5번 핀 줄) → j19 (SCL 묶음)
//   - 센서 쪽(g18·g19, h18·h19, 레일 전원)은 그대로
//
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled, 115200
//  라이브러리 필요 없음
// =====================================================================

#include <Wire.h>

#define PIN_SDA 6
#define PIN_SCL 5

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);   // 시리얼 모니터 연결 최대 3초 대기
  Serial.println("\n===== I2C 간단 테스트 (SDA 6번, SCL 5번 핀) =====");
}

void loop() {
  static int n = 0;
  n++;

  // 1) 선 상태: 센서 전원이 들어가 있으면 둘 다 HIGH
  pinMode(PIN_SDA, INPUT_PULLDOWN); pinMode(PIN_SCL, INPUT_PULLDOWN); delay(5);
  int sda = digitalRead(PIN_SDA), scl = digitalRead(PIN_SCL);

  // 2) 스캔
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setTimeOut(50);
  Serial.printf("[%d] 선: SDA %s, SCL %s | 발견:", n, sda ? "HIGH" : "LOW", scl ? "HIGH" : "LOW");
  int found = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      found++;
      const char* nm = a == 0x68 ? "MPU-9250" : a == 0x29 ? "VL53L1X" : a == 0x57 ? "MAX30102" : "?";
      Serial.printf(" 0x%02X(%s)", a, nm);
    }
  }
  if (!found) Serial.print(" 없음");
  Serial.println();
  Wire.end();

  if (!found) {
    if (!sda && !scl) Serial.println("     → 둘 다 LOW: 센서 전원 없음 (오른쪽 레일, 1번 줄 좌우 연결, a28·a29) 또는 점퍼가 18·19번 줄에 안 닿음");
    else if (sda && scl) Serial.println("     → 선은 정상: SDA·SCL이 바뀌었을 수 있음 (i29·i30 점퍼를 맞바꿔 보기)");
    else Serial.println("     → 한 선만 LOW: LOW인 쪽 점퍼 확인");
  }
  delay(2000);
}
