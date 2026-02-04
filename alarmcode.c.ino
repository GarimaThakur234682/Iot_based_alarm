#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SPI.h>
#include <SD.h>
#include <RTClib.h>
#include <SoftwareSerial.h>
#include <DFRobotDFPlayerMini.h>

#define CS_PIN     10
#define BELL_PIN   4
#define LCD_ADDR   0x27
#define BT_RX      2
#define BT_TX      3
#define DF_RX      8
#define DF_TX      9

LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
RTC_DS3231 rtc;
SoftwareSerial BTSerial(BT_RX, BT_TX); // Bluetooth
SoftwareSerial dfSerial(DF_RX, DF_TX); // DFPlayer
DFRobotDFPlayerMini dfplayer;

struct ClassEntry {
  uint16_t startMin;
  uint16_t duration;
  char courseCode[9];
};

const int MAX_CLASSES_PER_DAY = 10;
ClassEntry todaySchedule[MAX_CLASSES_PER_DAY];
int todayCount = 0;

const char* dayNames[7] = {
  "Sunday", "Monday", "Tuesday", "Wednesday",
  "Thursday", "Friday", "Saturday"
};

String receivedData = "";
bool newBluetoothData = false;

uint16_t timeToMinutes(const char* timeStr) {
  uint8_t hour = atoi(timeStr);
  const char* p = strchr(timeStr, ':');
  uint8_t minute = (p != NULL) ? atoi(p + 1) : 0;
  return (hour * 60) + minute;
}

void trim(char* str) {
  int len = strlen(str);
  while (len > 0 && isspace(str[len - 1])) str[--len] = '\0';
  int start = 0;
  while (isspace(str[start])) start++;
  if (start > 0) memmove(str, str + start, strlen(str + start) + 1);
}

bool parseCsvLine(char* line, const char* currentDay, ClassEntry& entry) {
  char* dayToken = strtok(line, ",");
  if (!dayToken) return false;
  trim(dayToken);
  if (strcmp(dayToken, currentDay) != 0) return false;
  char* timeToken = strtok(NULL, ",");
  char* durationToken = strtok(NULL, ",");
  char* courseCodeToken = strtok(NULL, ",");
  if (!timeToken || !durationToken || !courseCodeToken) return false;
  trim(timeToken); trim(durationToken); trim(courseCodeToken);
  entry.startMin = timeToMinutes(timeToken);
  entry.duration = atoi(durationToken);
  strncpy(entry.courseCode, courseCodeToken, 8);
  entry.courseCode[8] = '\0';
  return true;
}

void setup() {
  Serial.begin(9600);
  BTSerial.begin(9600);
  dfSerial.begin(9600);
  BTSerial.listen();

  lcd.init();
  lcd.backlight();
  pinMode(BELL_PIN, OUTPUT);
  digitalWrite(BELL_PIN, HIGH);

  if (!SD.begin(CS_PIN)) {
    lcd.setCursor(0, 0);
    lcd.print("SD Error");
    while (true);
  }

  if (!rtc.begin()) {
    lcd.setCursor(0, 0);
    lcd.print("RTC Error");
    while (true);
  }

  dfSerial.listen();  // Activate DFPlayer serial
  if (!dfplayer.begin(dfSerial)) {
    lcd.setCursor(0, 0);
    lcd.print("DFPlayer Error");
    while (true);
  }
  dfplayer.volume(30);
  BTSerial.listen();  // Switch back to Bluetooth

  DateTime now = rtc.now();
  const char* currentDay = dayNames[now.dayOfTheWeek()];

  File scheduleFile = SD.open("SCHEDULE.CSV");
  if (!scheduleFile) {
    lcd.setCursor(0, 0);
    lcd.print("CSV Not Found");
    while (true);
  }

  todayCount = 0;
  char lineBuffer[64];

  while (scheduleFile.available()) {
    int len = scheduleFile.readBytesUntil('\n', lineBuffer, 63);
    lineBuffer[len] = '\0';
    if (len < 5 || strncmp(lineBuffer, "Day,", 4) == 0) continue;
    ClassEntry newEntry;
    if (parseCsvLine(lineBuffer, currentDay, newEntry)) {
      if (todayCount < MAX_CLASSES_PER_DAY)
        todaySchedule[todayCount++] = newEntry;
    }
  }
  scheduleFile.close();
}

void loop() {
  DateTime now = rtc.now();
  uint16_t currentMins = now.hour() * 60 + now.minute();

  static uint16_t lastBellMinute = 9999;
  static uint16_t lastVoiceMinute = 9999;

  for (int i = 0; i < todayCount; i++) {
    if (currentMins == todaySchedule[i].startMin && currentMins != lastBellMinute) {
      digitalWrite(BELL_PIN, LOW);
      delay(5000);
      digitalWrite(BELL_PIN, HIGH);
      lastBellMinute = currentMins;
    }

    if (currentMins == todaySchedule[i].startMin - 5 && currentMins != lastVoiceMinute) {
      dfSerial.listen();        // Switch to DFPlayer
      dfplayer.play(1);         // Play voice alert
      delay(1000);
      BTSerial.listen();        // Switch back to Bluetooth
      lastVoiceMinute = currentMins;
    }
  }

  BTSerial.listen();  // Ensure Bluetooth is active

  while (BTSerial.available()) {
    char receivedChar = BTSerial.read();
    if (receivedChar == '\n' || receivedChar == '\r') {
      newBluetoothData = true;
    } else {
      receivedData += receivedChar;
    }
  }

  if (newBluetoothData && receivedData.length() > 0) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(receivedData.substring(0, 16));
    Serial.println(receivedData);
    receivedData = "";
    newBluetoothData = false;
    delay(3000);
    return;
  }

  int currentIndex = -1, nextIndex = -1;
  for (int i = 0; i < todayCount; i++) {
    if (currentMins >= todaySchedule[i].startMin &&
        currentMins < todaySchedule[i].startMin + todaySchedule[i].duration) {
      currentIndex = i;
    } else if (todaySchedule[i].startMin > currentMins && nextIndex == -1) {
      nextIndex = i;
    }
  }

  static bool showTime = true;
  lcd.clear();

  if (showTime) {
    lcd.setCursor(0, 0);
    lcd.print("Date:");
    lcd.print(now.day()); lcd.print("/");
    lcd.print(now.month()); lcd.print("/");
    lcd.print(now.year());

    lcd.setCursor(0, 1);
    lcd.print("Time:");
    if (now.hour() < 10) lcd.print("0");
    lcd.print(now.hour()); lcd.print(":");
    if (now.minute() < 10) lcd.print("0");
    lcd.print(now.minute());
  } else {
    lcd.setCursor(0, 0);
    lcd.print("Now: ");
    lcd.print((currentIndex == -1) ? "None" : todaySchedule[currentIndex].courseCode);

    lcd.setCursor(0, 1);
    lcd.print("Next: ");
    lcd.print((nextIndex == -1) ? "Free to go" : todaySchedule[nextIndex].courseCode);
  }

  showTime = !showTime;
  delay(3000);
}
