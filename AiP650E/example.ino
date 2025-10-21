#include <AiP650E.h>

void setup() {
  Serial.begin(115200);
  AiP650E.begin(5, 4);           // CLK=D5, DIO=D4
  AiP650E.setBrightness(0);     // BR=0 -> brightest
  delay(50);
  // show '1' at pos1, 'A' at pos2, special code 10 at pos3, raw segments at pos4
  AiP650E.setChar(1, 1);
  AiP650E.setChar(2, 'A');
  AiP650E.setChar(3, 10);       // special 10
  AiP650E.setSegments(4, 0xFF); // all segments
}

void loop() {
  // blink specials 11..14 while showing corresponding full-screen numbers
  // you can call setChar() and setSegments() anywhere in your program
  AiP650E.setChar(1, 1);
  AiP650E.setChar(2, 1);
  AiP650E.setChar(3, 1);
  AiP650E.setChar(4, 1);
  AiP650E.setSegments(pos, 0x00); // if want blank
  delay(200);
}
