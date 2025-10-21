// Serial -> 4-digit display with 4 specials + brightness (updated)
// Format: c1,c2,c3,c4(0-9,a-z),ssss(0or1,pm,:,-,°),b(0-3,0dark)
// Example: 3,a,A,c,0101,0
// CLK -> D5, DIO -> D4

#include <Arduino.h>

// pins
const uint8_t CLK_PIN = 5;
const uint8_t DIO_PIN = 4;

// device addresses / system
const uint8_t ADDR_DIG[4] = { 0x68, 0x6A, 0x6C, 0x6E };
const uint8_t SYS_INSTRUCTION = 0x48;

// local display buffer (one byte per digit, bit0=A ... bit6=G, bit7 = special/DP)
uint8_t displayBuf[4] = {0,0,0,0};

// mapping of 4 specials to (digit, mask). Adjust if your hardware differs.
struct SpecialMap { uint8_t digit; uint8_t mask; };
SpecialMap specialMap[4] = {
  {1, 0x80},
  {2, 0x80},
  {3, 0x80},
  {4, 0x80}
};

// basic digit patterns (0-9), bit7 reserved for specials/DP
const uint8_t digitSegs[10] = {
  0b00111111, //0
  0b00000110, //1
  0b01011011, //2
  0b01001111, //3
  0b01100110, //4
  0b01101101, //5
  0b01111101, //6
  0b00000111, //7
  0b01111111, //8
  0b01101111  //9
};

// A-Z approximate maps
const uint8_t letterSegs[26] = {
  0b01110111, // A
  0b01111100, // b
  0b00111001, // C
  0b01011110, // d
  0b01111001, // E
  0b01110001, // F
  0b00111101, // G
  0b01110110, // H
  0b00000110, // I
  0b00011110, // J
  0b01110101, // K (approx)
  0b00111000, // L
  0b00010101, // M (approx)
  0b00110111, // N (approx)
  0b00111111, // O
  0b01110011, // P
  0b01100111, // Q (approx)
  0b00110011, // r  <- replaced below with new mapping
  0b01101101, // S
  0b01111000, // t
  0b00111110, // U
  0b00111110, // V
  0b00011101, // W
  0b01110110, // X
  0b01101110, // Y
  0b01011011  // Z
};

// ----------------- low level two-wire primitives -----------------
inline void t_delay() { delayMicroseconds(2); }
inline void setDIOInput() { pinMode(DIO_PIN, INPUT); }
inline void setDIOOutput() { pinMode(DIO_PIN, OUTPUT); }
inline void dioHigh() { setDIOInput(); }            // release (open-drain)
inline void dioLow()  { setDIOOutput(); digitalWrite(DIO_PIN, LOW); }
inline void clkHigh() { digitalWrite(CLK_PIN, HIGH); }
inline void clkLow()  { digitalWrite(CLK_PIN, LOW); }

void startCondition() {
  clkHigh(); t_delay();
  dioHigh(); t_delay();
  dioLow();  t_delay();
  clkLow();  t_delay();
}
void stopCondition() {
  clkLow();  t_delay();
  dioLow();  t_delay();
  clkHigh(); t_delay();
  dioHigh(); t_delay();
  clkLow();  t_delay();
}

bool writeByteMSB(uint8_t b) {
  for (int i = 7; i >= 0; --i) {
    clkLow(); t_delay();
    if (b & (1 << i)) dioHigh(); else dioLow();
    t_delay();
    clkHigh(); t_delay();
  }
  // 9th clock: release and read ACK
  clkLow(); t_delay();
  dioHigh(); t_delay();
  clkHigh(); t_delay();
  bool ack = (digitalRead(DIO_PIN) == LOW);
  clkLow(); t_delay();
  return ack;
}

bool writeAddrData(uint8_t addr, uint8_t data) {
  startCondition();
  bool ok = writeByteMSB(addr) && writeByteMSB(data);
  stopCondition();
  return ok;
}

// update one digit from displayBuf
bool updateDigit(uint8_t digitIndex) {
  if (digitIndex < 1 || digitIndex > 4) return false;
  return writeAddrData(ADDR_DIG[digitIndex - 1], displayBuf[digitIndex - 1]);
}
void updateAll() {
  for (uint8_t i = 1; i <= 4; ++i) updateDigit(i);
}

// brightness mapping: input 0..3 -> actual BR {3,5,7,1}
uint8_t mapBrightnessInputToBR(uint8_t in) {
  // in: 0..3
  const uint8_t mapping[4] = {2, 4, 6, 0};
  if (in > 3) in = 0;
  return mapping[in];
}

// set brightness BR 0..7 (0 = brightest according to datasheet mapping used earlier)
bool setBrightness(uint8_t levelInput) {
  // levelInput: 0..3 per new requirement
  if (levelInput > 3) levelInput = 0;
  uint8_t br = mapBrightnessInputToBR(levelInput);
  if (br > 7) br = 7;
  uint8_t BR_bits = (br & 0x07) << 3; // B3..B5
  uint8_t D_bit = 0x01; // display on
  uint8_t disp = BR_bits | D_bit;
  startCondition();
  bool ok = writeByteMSB(SYS_INSTRUCTION) && writeByteMSB(disp);
  stopCondition();
  return ok;
}

// char -> segment byte
uint8_t charToSeg(char c) {
  if (c == ' ' || c == 0) return 0x00;
  if (c >= '0' && c <= '9') return digitSegs[c - '0'];
  if (c >= 'A' && c <= 'Z') {
    // special-case 'r' mapping override below won't be reached for uppercase R
    return letterSegs[c - 'A'];
  }
  if (c >= 'a' && c <= 'z') {
    char lc = c;
    if (lc == 'r') {
      // new mapping: only G and E
      return 0b01010000; // bit6 (G)=1, bit4 (E)=1 -> 0x50
    }
    return letterSegs[lc - 'a']; // map lower to upper approx
  }
  // punctuation
  if (c == '-') return 0b01000000; // G
  if (c == '_') return 0b00001000; // D
  return 0x00; // unrecognized -> blank
}

// set segments for pos (1..4) directly (overwrites low 7 bits; preserves high special bits)
void setSegments(uint8_t pos, uint8_t seg) {
  if (pos < 1 || pos > 4) return;
  // preserve special bits (bit7 and any others you want to keep). We assume bit7 used by specials.
  uint8_t preserveMask = 0x80; // change if other high bits used
  uint8_t preserve = displayBuf[pos - 1] & preserveMask;
  displayBuf[pos - 1] = (seg & 0x7F) | preserve;
  updateDigit(pos);
}

// set a logical character at pos (1..4) using charToSeg, writes immediately
void setCharAt(uint8_t pos, char c) {
  setSegments(pos, charToSeg(c));
}

// set/clear internal special index 0..3 and update
void setInternalSpecial(uint8_t idx, bool on) {
  if (idx >= 4) return;
  uint8_t d = specialMap[idx].digit;
  uint8_t m = specialMap[idx].mask;
  if (on) displayBuf[d - 1] |= m;
  else    displayBuf[d - 1] &= ~m;
  updateDigit(d);
}

// show "ERR" across digits when input malformed
void showErr() {
  // "ERR " : E R R blank
  // E and r patterns
  uint8_t E = 0b01111001;
  // 'r' now should be shown using new mapping (G+E) -> 0x50
  uint8_t rnew = 0b01010000;
  displayBuf[0] = E;
  displayBuf[1] = rnew;
  displayBuf[2] = rnew;
  displayBuf[3] = 0x00;
  updateAll();
}

// parse received line in format c1,c2,c3,c4,ssss,b
bool parseAndDisplay(String line) {
  line.trim();
  if (line.length() == 0) return false;
  // split by commas into 6 tokens
  const uint8_t EXPECT = 6;
  String toks[EXPECT];
  uint8_t idx = 0;
  int start = 0;
  for (int i = 0; i <= line.length() && idx < EXPECT; ++i) {
    if (i == line.length() || line.charAt(i) == ',') {
      toks[idx++] = line.substring(start, i);
      start = i + 1;
    }
  }
  if (idx != EXPECT) return false;

  // each of first 4 tokens should be 1-char (or empty for blank)
  char ch[4];
  for (uint8_t i = 0; i < 4; ++i) {
    toks[i].trim();
    if (toks[i].length() == 0) ch[i] = ' ';
    else ch[i] = toks[i].charAt(0);
  }

  // 5th token: 4 booleans like "0101"
  toks[4].trim();
  if (toks[4].length() != 4) return false;
  bool flags[4];
  for (uint8_t i = 0; i < 4; ++i) {
    char f = toks[4].charAt(i);
    if (f == '0') flags[i] = false;
    else if (f == '1') flags[i] = true;
    else return false;
  }

  // 6th token: brightness 0..3 (single digit)
  toks[5].trim();
  if (toks[5].length() == 0) return false;
  int br_in = toks[5].toInt();
  if (br_in < 0 || br_in > 3) return false;

  // valid -> set brightness, set chars, set specials
  setBrightness((uint8_t)br_in);

  // set chars (do not touch special bits except we preserve them)
  for (uint8_t i = 0; i < 4; ++i) {
    setCharAt(i + 1, ch[i]);
  }
  // apply flags: flags string bit0 corresponds to special 11 (internal 0) etc.
  for (uint8_t i = 0; i < 4; ++i) {
    setInternalSpecial(i, flags[i]);
  }
  return true;
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  pinMode(CLK_PIN, OUTPUT);
  digitalWrite(CLK_PIN, LOW);
  pinMode(DIO_PIN, INPUT); // release
  delay(20);
  // clear buffer & enable display
  for (uint8_t i = 0; i < 4; ++i) { displayBuf[i] = 0x00; writeAddrData(ADDR_DIG[i], 0x00); }
  // default brightness input 3 -> mapped to BR=1 (brighter)
  setBrightness(3);
  Serial.println("Ready. Send lines like: 3,a,A,c,0101,0");
}

String rxLine = "";

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      String line = rxLine;
      rxLine = "";
      bool ok = parseAndDisplay(line);
      if (!ok) {
        showErr();
        Serial.println("ERR: bad format");
      } else {
        Serial.println("OK");
      }
    } else {
      if (rxLine.length() < 64) rxLine += c;
    }
  }
}
