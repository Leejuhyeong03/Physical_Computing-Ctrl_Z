// =====================================================================
//  DS18B20 단독 테스트 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled, 115200
//
//  최소 회로 (레일 안 씀, 보드 핀 줄에 바로 꽂음)
//   보드 2번 핀 줄(25번 줄) : 노랑(DQ) + 4.7kΩ 한쪽
//   보드 3.3V 핀 줄(28번 줄): 빨강(VDD) + 4.7kΩ 다른 쪽
//   보드 G 핀 줄(29번 줄)   : 검정(GND)
//
//  필요한 라이브러리: OneWire, DallasTemperature
// =====================================================================

#include <OneWire.h>
#include <DallasTemperature.h>

#define PIN_DQ 2

OneWire ow(PIN_DQ);
DallasTemperature ds(&ow);

void diagnose() {
  // 1) 풀업: 아무것도 안 할 때 DQ 선이 3.3V(HIGH)여야 함
  pinMode(PIN_DQ, INPUT_PULLDOWN); delay(5);
  int idle = digitalRead(PIN_DQ);
  pinMode(PIN_DQ, INPUT);
  Serial.printf("  풀업(4.7kΩ): %s\n", idle ? "OK" : "없음 → 4.7kΩ이 25번 줄과 28번 줄에 꽂혔는지");

  // 2) 센서 응답: 리셋 신호를 보내면 센서가 선을 잠깐 LOW로 당김
  bool present = ow.reset();
  Serial.printf("  센서 응답: %s\n", present ? "있음" : "없음");
  if (idle && !present) {
    Serial.println("  → 풀업은 정상인데 센서가 대답 안 함:");
    Serial.println("     · 노랑 선이 25번 줄에 확실히 닿는지 (가닥을 꼬아 점퍼 핀에 감기)");
    Serial.println("     · 빨강 28번 줄, 검정 29번 줄인지");
    Serial.println("     · 프로브 끝이 뜨거우면 빨강·검정이 바뀐 것 → 바로 USB 분리");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n===== DS18B20 단독 테스트 =====");
  diagnose();
  ds.begin();
  Serial.printf("  발견: %d개\n", ds.getDeviceCount());

  // 발견된 센서 고유 번호 출력 (나중에 A·B 구분에 씀)
  DeviceAddress addr;
  for (int i = 0; i < ds.getDeviceCount(); i++) {
    if (ds.getAddress(addr, i)) {
      Serial.printf("  센서 %d 주소: ", i);
      for (int k = 0; k < 8; k++) Serial.printf("%02X", addr[k]);
      Serial.println();
    }
  }
  Serial.println("\n2초마다 온도 출력. 프로브 끝을 손으로 쥐면 올라가야 정상");
}

void loop() {
  static int count = 0;
  ds.requestTemperatures();
  int n = ds.getDeviceCount();
  if (n == 0) {
    Serial.println("  센서 없음. 배선 확인 후 RST (10초마다 다시 진단)");
    if (++count % 5 == 0) diagnose();
  } else {
    for (int i = 0; i < n; i++) Serial.printf("  센서 %d: %.2f°C   ", i, ds.getTempCByIndex(i));
    Serial.println();
  }
  delay(2000);
}
