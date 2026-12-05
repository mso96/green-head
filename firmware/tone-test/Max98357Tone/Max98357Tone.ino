#include <Arduino.h>
#include "tone.h"
void setup() {
    Serial.begin(115200);
    delay(1000);
    tone_run();
}
void loop() {}
