#include <WiFi.h>
#include <PubSubClient.h>
#include <ESP32Servo.h>

// Identitas Mahasiswa: Rindiani Nurcahyani (301230060)
const String DEVICE_ID = "arm_301230060";

// Konfigurasi Wi-Fi Virtual Wokwi
const char* ssid = "Wokwi-GUEST";
const char* password = "";

// Konfigurasi Broker MQTT Publik
const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

WiFiClient espClient;
PubSubClient client(espClient);

// Objek Servo
Servo servoBase;
Servo servoShoulder;
Servo servoElbow;
Servo servoGripper;

// Pemetaan Pin GPIO ESP32
const int pinBase = 13;
const int pinShoulder = 14;
const int pinElbow = 27;
const int pinGripper = 26;
const int pinLedStatus = 2;
const int pinBtnHome = 32;     // Push Button (Aktif LOW)
const int pinLimitSwitch = 33; // Slide Switch: Kiri (LOW) = NORMAL, Kanan (HIGH) = LIMIT REACHED

// Sudut awal masing-masing sendi
int curBase = 90;
int curShoulder = 90;
int curElbow = 90;
int curGripper = 45;

bool lastLimitState = false;

void setup_wifi() {
  delay(10);
  Serial.println();
  Serial.print("Menghubungkan ke Wi-Fi: ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi Terhubung!");
  Serial.print("Alamat IP: ");
  Serial.println(WiFi.localIP());
}

// Mengirim sudut aktual ke Web Dashboard (Telemetri)
void publishTelemetry() {
  if (!client.connected()) return;
  String topic = "praktikum/" + DEVICE_ID + "/telemetry/angles";
  String payload = "{\"base\":" + String(curBase) +
                   ",\"shoulder\":" + String(curShoulder) +
                   ",\"elbow\":" + String(curElbow) +
                   ",\"gripper\":" + String(curGripper) + "}";
  client.publish(topic.c_str(), payload.c_str());
}

// Mengirim status Limit Switch ke Web Dashboard
void publishLimitStatus(bool isTriggered) {
  if (!client.connected()) return;
  String topic = "praktikum/" + DEVICE_ID + "/status/limit";
  client.publish(topic.c_str(), isTriggered ? "LIMIT_REACHED" : "NORMAL");
}

// Diatur agar posisi awal (kiri/LOW) = NORMAL, geser ke kanan (HIGH) = LIMIT REACHED
bool isLimitActive() {
  return (digitalRead(pinLimitSwitch) == HIGH);
}

// Menggerakkan satu servo secara halus (smooth movement) dengan cek Limit Switch
void moveSmooth(Servo &srv, int &curAngle, int targetAngle, const char* namaSendi) {
  targetAngle = constrain(targetAngle, 0, 180);
  int step = (targetAngle > curAngle) ? 1 : -1;

  while (curAngle != targetAngle) {
    if (isLimitActive()) {
      Serial.println("BAHAYA: Limit Switch Terpicu! Gerakan dihentikan.");
      publishLimitStatus(true);
      break;
    }
    curAngle += step;
    srv.write(curAngle);
    delay(15);
  }
  Serial.print("Preset -> ");
  Serial.print(namaSendi);
  Serial.print(" | Sudut: ");
  Serial.println(curAngle);
  publishTelemetry();
}

// Menggerakkan semua servo ke posisi preset secara berurutan & halus
void runPresetSequence(int tBase, int tShoulder, int tElbow, int tGripper) {
  if (isLimitActive()) return;
  moveSmooth(servoBase, curBase, tBase, "Base");
  moveSmooth(servoShoulder, curShoulder, tShoulder, "Shoulder");
  moveSmooth(servoElbow, curElbow, tElbow, "Elbow");
  moveSmooth(servoGripper, curGripper, tGripper, "Gripper");
}

void callback(char* topic, byte* payload, unsigned int length) {
  String topikStr = String(topic);
  String pesanStr = "";
  for (unsigned int i = 0; i < length; i++) {
    pesanStr += (char)payload[i];
  }

  // Tolak semua perintah gerak jika Limit Switch sedang aktif
  if (isLimitActive()) {
    Serial.println("Perintah ditolak: Limit Switch aktif!");
    publishLimitStatus(true);
    return;
  }

  if (topikStr.endsWith("/preset")) {
    Serial.print("Topik: ");
    Serial.print(topikStr);
    Serial.print(" | Preset: ");
    Serial.println(pesanStr);

    int c1 = pesanStr.indexOf(',');
    int c2 = pesanStr.indexOf(',', c1 + 1);
    int c3 = pesanStr.indexOf(',', c2 + 1);
    if (c1 > 0 && c2 > c1 && c3 > c2) {
      int b = pesanStr.substring(0, c1).toInt();
      int s = pesanStr.substring(c1 + 1, c2).toInt();
      int e = pesanStr.substring(c2 + 1, c3).toInt();
      int g = pesanStr.substring(c3 + 1).toInt();
      runPresetSequence(b, s, e, g);
    }
  } else {
    int sudut = constrain(pesanStr.toInt(), 0, 180);
    Serial.print("Topik: ");
    Serial.print(topikStr);
    Serial.print(" | Sudut: ");
    Serial.println(sudut);

    if (topikStr.endsWith("/base")) {
      curBase = sudut;
      servoBase.write(curBase);
    } else if (topikStr.endsWith("/shoulder")) {
      curShoulder = sudut;
      servoShoulder.write(curShoulder);
    } else if (topikStr.endsWith("/elbow")) {
      curElbow = sudut;
      servoElbow.write(curElbow);
    } else if (topikStr.endsWith("/gripper")) {
      curGripper = sudut;
      servoGripper.write(curGripper);
    }
    publishTelemetry();
  }
}

void reconnect() {
  while (!client.connected()) {
    digitalWrite(pinLedStatus, LOW);
    Serial.print("Menghubungkan ke MQTT Broker...");
    String clientId = "ESP32Arm-" + DEVICE_ID + "-" + String((uint32_t)esp_random(), HEX);

    if (client.connect(clientId.c_str())) {
      Serial.println("Terhubung!");
      digitalWrite(pinLedStatus, HIGH);
      String subTopic = "praktikum/" + DEVICE_ID + "/cmd/#";
      client.subscribe(subTopic.c_str());
      Serial.println("Subscribe ke: " + subTopic);
      Serial.println(isLimitActive() ? "STATUS: LIMIT REACHED!" : "STATUS: NORMAL (Siap menerima perintah)");
      Serial.println("Posisi Awal -> Base: 90 | Shoulder: 90 | Elbow: 90 | Gripper: 45");
      publishTelemetry();
      publishLimitStatus(isLimitActive());
    } else {
      Serial.print("Gagal, rc=");
      Serial.print(client.state());
      Serial.println(" mencoba lagi dalam 2 detik...");
      delay(2000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(pinLedStatus, OUTPUT);
  pinMode(pinBtnHome, INPUT_PULLUP);
  pinMode(pinLimitSwitch, INPUT);

  servoBase.attach(pinBase, 500, 2400);
  servoShoulder.attach(pinShoulder, 500, 2400);
  servoElbow.attach(pinElbow, 500, 2400);
  servoGripper.attach(pinGripper, 500, 2400);

  // Posisi awal (Home Position)
  servoBase.write(curBase);
  servoShoulder.write(curShoulder);
  servoElbow.write(curElbow);
  servoGripper.write(curGripper);

  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  client.setKeepAlive(60); // Menjaga koneksi tetap stabil pada simulasi Wokwi
  client.setCallback(callback);

  lastLimitState = isLimitActive();
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  // Cek perubahan status Limit Switch secara real-time
  bool currentLimit = isLimitActive();
  if (currentLimit != lastLimitState) {
    lastLimitState = currentLimit;
    publishLimitStatus(currentLimit);
    Serial.println(currentLimit ? "STATUS: LIMIT REACHED!" : "STATUS: NORMAL");
  }

  // Cek tombol Push Button Home Position di Wokwi
  if (digitalRead(pinBtnHome) == LOW) {
    delay(50);
    if (digitalRead(pinBtnHome) == LOW && !isLimitActive()) {
      Serial.println("Tombol Home Fisik Ditekan -> Menuju Home Position");
      runPresetSequence(90, 90, 90, 45);
      while (digitalRead(pinBtnHome) == LOW);
    }
  }
}