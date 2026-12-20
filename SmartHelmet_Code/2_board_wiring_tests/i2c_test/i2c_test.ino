// =====================================================================
//  I2C 단독 테스트: MPU-9250 + VL53L1X (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled, 115200
//
//  배선 (설계도 v2 기준): I2C는 SDA = GPIO6, SCL = GPIO5
//   점퍼 i29 → j18 (SDA), i30 → j19 (SCL)
//   MPU-9250 SDA g18, SCL g19 / VL53L1X SDA h18, SCL h19 / 전원은 오른쪽 레일
//
//  필요한 라이브러리: VL53L1X (Pololu)
// =====================================================================

#include <Wire.h>
#include <VL53L1X.h>

#define PIN_SDA 6
#define PIN_SCL 5

VL53L1X tof;
bool hasMpu = false, hasTof = false;

bool i2cHas(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }

void lineCheck() {
  // 센서에 전원이 들어가 있으면 모듈의 풀업 저항 때문에 두 선이 HIGH여야 함
  Wire.end();
  pinMode(PIN_SDA, INPUT_PULLDOWN); pinMode(PIN_SCL, INPUT_PULLDOWN); delay(5);
  int sda = digitalRead(PIN_SDA), scl = digitalRead(PIN_SCL);
  Wire.begin(PIN_SDA, PIN_SCL);
  Serial.printf("[1] 선 진단: SDA(6번 핀) %s / SCL(5번 핀) %s\n",
                sda ? "HIGH" : "LOW", scl ? "HIGH" : "LOW");
  if (!sda && !scl) Serial.println("    → 둘 다 LOW: 센서 전원(오른쪽 레일)이 안 들어가거나, 점퍼 i29→j18·i30→j19가 안 닿음");
  else if (!sda)    Serial.println("    → SDA만 LOW: SDA 쪽(i29→j18, 18번 줄) 선 확인");
  else if (!scl)    Serial.println("    → SCL만 LOW: SCL 쪽(i30→j19, 19번 줄) 선 확인");
  else              Serial.println("    → 정상");
}

void scan() {
  Serial.print("[2] I2C 스캔:");
  int n = 0;
  for (uint8_t a = 1; a < 127; a++) if (i2cHas(a)) { Serial.printf(" 0x%02X", a); n++; }
  Serial.println(n ? "" : " 없음");
  hasMpu = i2cHas(0x68);
  hasTof = i2cHas(0x29);
  Serial.printf("    MPU-9250(0x68) %s / VL53L1X(0x29) %s\n", hasMpu ? "OK" : "없음", hasTof ? "OK" : "없음");
  if (i2cHas(0x69)) Serial.println("    0x69 보임: MPU-9250의 AD0 핀이 3.3V에 닿아 있음 → 비워 두기");
  if (n == 0)       Serial.println("    → 하나도 없으면 SDA·SCL을 서로 바꿔 꽂아 보기 (i29·i30 점퍼 맞바꾸기)");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n===== I2C 단독 테스트 (MPU-9250 + VL53L1X) =====");
  Wire.begin(PIN_SDA, PIN_SCL);
  lineCheck();
  scan();

  if (hasMpu) {
    Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0); Wire.endTransmission();
    Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();
    Wire.beginTransmission(0x68); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission();
  }
  if (hasTof) {
    tof.setTimeout(200);
    if (tof.init()) { tof.setDistanceMode(VL53L1X::Short); tof.startContinuous(50); }
    else { Serial.println("    VL53L1X 초기화 실패 (USB를 뺐다 다시 꽂기)"); hasTof = false; }
  }
  Serial.println("\n[3] 0.5초마다: MPU 가속도 합·회전 | VL53L1X 거리");
  Serial.println("    가만히 두면 약 1.00g, 흔들면 커짐 / 손을 가까이 대면 거리가 줄어듦");
}

void loop() {
  static uint32_t last = 0, lastScan = 0;
  if (millis() - last < 500) return;
  last = millis();

  // 둘 다 없으면 5초마다 다시 진단 (배선 고치면서 보기)
  if (!hasMpu && !hasTof) {
    if (millis() - lastScan > 5000) { lastScan = millis(); Serial.println(); lineCheck(); scan(); }
    return;
  }

  if (hasMpu) {
    Wire.beginTransmission(0x68); Wire.write(0x3B); Wire.endTransmission(false);
    if (Wire.requestFrom(0x68, 14) == 14) {
      int16_t v[7];
      for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
      float ax = v[0] / 4096.0, ay = v[1] / 4096.0, az = v[2] / 4096.0;
      float gx = v[4] / 65.5, gy = v[5] / 65.5, gz = v[6] / 65.5;
      Serial.printf("  MPU %4.2fg %6.1f°/s", sqrt(ax*ax + ay*ay + az*az), sqrt(gx*gx + gy*gy + gz*gz));
    } else Serial.print("  MPU 읽기 실패");
  } else Serial.print("  MPU -");

  if (hasTof) {
    if (tof.dataReady()) Serial.printf("  |  거리 %4d mm", tof.read(false));
    else Serial.print("  |  거리 (측정 중)");
  } else Serial.print("  |  VL53L1X -");
  Serial.println();
}
