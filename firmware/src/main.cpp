#include "Arduino.h"
#include "supervisor.h"

void setup() { supervisor::begin(); }
void loop()  { supervisor::tick(); delay(1); }
